/*
 * chromed.c -- event-driven chrome restorer for the K7 hybrid UI.
 *
 * Watches com.lab126.appmgrd app activation events (via the blocking
 * `lipc-wait-event` tool, parsed with popen -- event-driven, no polling
 * loop) and, on the transition reader -> (anything else), runs the
 * restore script once.  openlipc is used for direct property access
 * (chromeState sanity check) and KPP liveness probing.
 *
 * No EVIOCGRAB, no X grabs: purely lipc + shelling out.
 *
 * Build (see also tools/Makefile; -llipc comes from device /usr/lib at
 * link time -- no liblipc is checked into tools/xlib, so either copy one
 * off-device or link with -static against a sysroot that has it):
 *   zig cc -target arm-linux-gnueabi.2.20 -O2 -Wall -Wextra \
 *          -I tools/include \
 *          -o chromed chromed.c -llipc
 *
 * Run:
 *   chromed [/mnt/us/kpp/restore-chrome.sh] &
 *
 * Exit conditions:
 *   - SIGTERM/SIGINT -> clean exit
 *   - lipc-wait-event dies repeatedly or winmgr stops answering
 *     (KPP/framework dead) -> exits quietly with status 0.
 */

#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <openlipc.h>

#define WINMGR   "com.lab126.winmgr"
#define APPMGRD  "com.lab126.appmgrd"
#define READER   "com.lab126.booklet.reader"
#define LOG_PATH "/mnt/us/kpp/chromed.log"
#define DEFAULT_SCRIPT "/mnt/us/kpp/restore-chrome.sh"
#define RESTORE_COOLDOWN_S 3   /* don't re-fire within this window */
#define WEGEVCMD_MAX 512

static FILE *logf;
static volatile sig_atomic_t got_sig = 0;

static void on_sig(int s) { (void)s; got_sig = 1; }

static void xlog(const char *fmt, ...)
{
    time_t t = time(NULL);
    struct tm tm;
    char ts[32];
    va_list ap;

    if (!logf)
        return;
    localtime_r(&t, &tm);
    strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", &tm);
    fprintf(logf, "%s chromed[%d]: ", ts, (int)getpid());
    va_start(ap, fmt);
    vfprintf(logf, fmt, ap);
    va_end(ap);
    fputc('\n', logf);
    fflush(logf);
}

/* --- openlipc direct access ---------------------------------------- */

static LIPC *lipc;

static int chrome_state(int *state)
{
    return LipcGetIntProperty(lipc, WINMGR, "chromeState", state) == LIPC_OK;
}

/* KPP dead -> exit quietly: if winmgr doesn't answer lipc at all the
 * framework is gone; restore would be pointless. */
static int lipc_alive(void)
{
    int st;
    return chrome_state(&st);
}

/* --- event stream --------------------------------------------------- */
/*
 * NOTE (ASSUMPTION to verify on 5.12.2.2): event names below.  Probe:
 *   lipc-wait-event -s 0 -t 60 com.lab126.appmgrd:*   # then open/exit reader
 *   lipc-probe -a                                     # full source dump
 * Known-good 5.x names: appActive, appDeactivate (both carry the app id
 * as string param).  historyChange exists on some builds; we subscribe to
 * the whole source so unknown-but-useful events still show up in the log.
 */
static const char *wait_spec = APPMGRD ":*";

static char wegev[WEGEVCMD_MAX];

static void build_wegev_cmd(void)
{
    snprintf(wegev, sizeof wegev,
             "lipc-wait-event -s 0 %s 2>>" LOG_PATH, wait_spec);
}

/*
 * Parse one lipc-wait-event output line, e.g.
 *   com.lab126.appmgrd:appDeactivate("com.lab126.booklet.reader")
 * Returns 1 if the active app changed and *appid holds the new one.
 */
static int parse_line(char *line, char *appid, size_t appid_sz)
{
    char *colon, *q;

    line[strcspn(line, "\r\n")] = '\0';
    colon = strchr(line, ':');
    if (!colon)
        return 0;
    xlog("evt %s", line);
    q = strchr(colon, '\"');
    if (!q)
        return 0;
    ++q;
    char *end = strchr(q, '\"');
    if (!end)
        return 0;
    *end = '\0';
    snprintf(appid, appid_sz, "%s", q);
    return 1;
}

/* --- restore -------------------------------------------------------- */

static time_t last_restore;

static void run_restore(const char *script)
{
    time_t now = time(NULL);

    if (last_restore && now - last_restore < RESTORE_COOLDOWN_S) {
        xlog("restore suppressed (cooldown)");
        return;
    }
    last_restore = now;
    xlog("running %s", script);
    if (system(script) != 0)
        xlog("restore script exit != 0");
    else
        xlog("restore done");
}

/* --- main ------------------------------------------------------------ */

int main(int argc, char **argv)
{
    const char *script = (argc > 1) ? argv[1] : DEFAULT_SCRIPT;
    char line[512], appid[128];
    char cur_app[128] = "";
    int fails = 0;
    FILE *ev;
    struct sigaction sa;

    logf = fopen(LOG_PATH, "a");
    setvbuf(stdout, NULL, _IONBF, 0);

    lipc = LipcOpenNoName();
    if (!lipc) {
        xlog("LipcOpenNoName failed; framework down -> exit");
        return 0;               /* quiet exit: nothing to watch over */
    }

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_sig;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);

    build_wegev_cmd();
    xlog("start, script=%s spec=%s", script, wait_spec);

    while (!got_sig) {
        if (!lipc_alive()) {
            xlog("winmgr unreachable -> quiet exit");
            return 0;
        }
        ev = popen(wegev, "r");
        if (!ev) {
            xlog("popen lipc-wait-event failed: %s", strerror(errno));
            sleep(5);
            if (++fails > 5)
                return 0;
            continue;
        }
        fails = 0;
        while (!got_sig && fgets(line, sizeof line, ev)) {
            if (!parse_line(line, appid, sizeof appid))
                continue;
            /* Track the foreground app; fire on reader -> non-reader. */
            if (strcmp(appid, cur_app) == 0)
                continue;
            xlog("active: %s -> %s", cur_app[0] ? cur_app : "(none)", appid);
            snprintf(cur_app, sizeof cur_app, "%s", appid);
            if (strcmp(appid, READER) != 0) {
                int st;
                /* Only restore if chrome actually got lowered. */
                if (chrome_state(&st) && st == 0)
                    run_restore(script);
            }
        }
        pclose(ev);
        /* lipc-wait-event exiting normally shouldn't happen (no -t);
         * treat as transient. */
        xlog("wait-event stream ended; reconnecting");
        sleep(1);
        if (++fails > 20) {
            xlog("stream keeps dying -> quiet exit");
            return 0;
        }
    }

    xlog("signal -> exit");
    if (lipc)
        LipcClose(lipc);
    if (logf)
        fclose(logf);
    return 0;
}
