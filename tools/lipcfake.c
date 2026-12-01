#define _GNU_SOURCE
/*
 * Build (V1-safe lipcfake + appmgrd/close + juno status bar props):
 *   zig cc -target arm-linux-gnueabi.2.20 -shared -fPIC -O2 \
 *     -Wl,--hash-style=sysv -Wl,-z,lazy -Itools/include \
 *     -o tools/lipcfake.so tools/lipcfake.c -ldl
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <dlfcn.h>
#include <openlipc.h>

static void lg(const char *fmt, ...) __attribute__((format(printf,1,2)));
static void lg(const char *fmt, ...) {
    FILE *f = fopen("/mnt/us/kpp/lipc_fake.log", "a");
    if (!f) return;
    va_list ap; va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

typedef LIPCcode (*geti_t)(LIPC*, const char*, const char*, int*);
typedef LIPCcode (*seti_t)(LIPC*, const char*, const char*, int);
typedef LIPCcode (*gets_t)(LIPC*, const char*, const char*, char**);
typedef LIPCcode (*sets_t)(LIPC*, const char*, const char*, const char*);

/* Reader chrome config served to V2 in place of com.lab126.chromebar's
 * lastChromeConfig (5.12 has no such property). File lets us iterate without
 * rebuilding. */
static int reader_foreground(void) {
    /* cheap check via appmgrd; falls back to "yes" when lipc is unavailable */
    FILE *f = popen("LD_PRELOAD= lipc-get-prop com.lab126.appmgrd activeApp 2>/dev/null", "r");
    if (!f) return 1;
    char buf[128] = {0};
    size_t n = fread(buf, 1, sizeof(buf)-1, f);
    pclose(f);
    return n > 0 && strstr(buf, "booklet.reader") != NULL;
}

static const char *kpp_chrome_config(void) {
    static char buf[8192];
    FILE *f = fopen("/mnt/us/kpp/reader_chrome.json", "r");
    if (!f) return NULL;
    size_t n = fread(buf, 1, sizeof(buf)-1, f);
    fclose(f);
    buf[n] = 0;
    return buf[0] ? buf : NULL;
}

static void lgf(const char *fmt, ...) {
    char buf[512];
    __builtin_va_list ap; __builtin_va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    __builtin_va_end(ap);
    lg(buf);
}
static int eq(const char *a, const char *b) { return a && b && !strcmp(a,b); }

/* ------------------------------------------------------------------
 * JunoStatusBarDriver (5.13.7) status-bar props, mapped onto 5.12.
 * Extracted from libJunoStatusBarShared.so disassembly
 * (LipcDeviceSettingStates::* literal pools), verified name map:
 *   GETS powerd/battStateInfo           -> real powerd/battStateInfo
 *   GETI  powerd/isCharging             -> JSON "charging" of battStateInfo
 *   GETI  powerd/batteryLevel           -> JSON "aggr_batt" of battStateInfo
 *   GETS wifid/signalStrength           -> real wifid/signalStrength
 *   GETI  cmd/wirelessEnable            -> cmState == CONNECTED
 *   GETS cmd/activeInterface (wifiType) -> "wlan" when connected
 *   GETI  wan/serviceState              -> 0 (K7 has no WWAN)
 *   GETI  deviced/usbaudioConnected     -> 0
 * Values fetched once per GET via `lipc-get-prop` popen (LD_PRELOAD
 * cleared so the child doesn't re-enter us), cached 5 s.
 * ------------------------------------------------------------------ */

static time_t juno_cache_t;          /* epoch of last cache fill */
static char   juno_batt_state[512];  /* powerd/battStateInfo */
static char   juno_sig[64];          /* wifid/signalStrength */
static char   juno_cmstate[64];      /* wifid/cmState */
static int    juno_valid;

/* read a single string prop with a clean environment; NULL on failure */
static char *lipc_real_gets(const char *svc, const char *prop, char *out, size_t n) {
    char cmd[512];
    snprintf(cmd, sizeof(cmd),
             "LD_PRELOAD= lipc-get-prop -s %s %s 2>/dev/null", svc, prop);
    FILE *f = popen(cmd, "r");
    if (!f) return NULL;
    if (!fgets(out, (int)n, f)) { pclose(f); return NULL; }
    pclose(f);
    size_t l = strlen(out);
    while (l && (out[l-1]=='\n' || out[l-1]=='\r' || out[l-1]==' ')) out[--l] = 0;
    return l ? out : NULL;
}

static void juno_refresh(void) {
    time_t now = time(NULL);
    if (juno_valid && now - juno_cache_t < 5) return;
    char b[512], s[64], c[64];
    char *rb = lipc_real_gets("com.lab126.powerd","battStateInfo",b,sizeof b);
    char *rs = lipc_real_gets("com.lab126.wifid","signalStrength",s,sizeof s);
    char *rc = lipc_real_gets("com.lab126.wifid","cmState",c,sizeof c);
    int changed = 0;
    if (rb) { if (strcmp(b, juno_batt_state)) changed = 1; strcpy(juno_batt_state, b); }
    else juno_batt_state[0] = 0;
    if (rs) { if (strcmp(s, juno_sig)) changed = 1; strcpy(juno_sig, s); }
    else juno_sig[0] = 0;
    if (rc) { if (strcmp(c, juno_cmstate)) changed = 1; strcpy(juno_cmstate, c); }
    else strcpy(juno_cmstate, "DISCONNECTED");
    juno_cache_t = now;
    juno_valid = 1;
    if (changed)
        lgf("JUNO refresh battStateInfo=%s signalStrength=%s cmState=%s",
            juno_batt_state, juno_sig, juno_cmstate);
}

/* pull an int field out of the battStateInfo JSON ("key":value) */
static int juno_json_int(const char *key, int def) {
    const char *p = strstr(juno_batt_state, key);
    if (!p) return def;
    p = strchr(p + strlen(key), ':');
    if (!p) return def;
    return atoi(p + 1);
}

static int juno_battery_level(void)      { return juno_json_int("aggr_batt", 0); }
static int juno_is_charging(void)        {
    const char *p = strstr(juno_batt_state, "\"charging\":true");
    return p ? 1 : 0;
}

/* Value for the faked appmgrd/activeView, read from a file so it can be
 * switched at runtime: /mnt/us/kpp/activeview  (default LEGACY_HOME) */
static const char *fake_active_view(void) {
    static char buf[128];
    /* Dynamic mode: when the file contains "AUTO", mirror the REAL appmgrd
     * activeApp (settings/browser/... opened from the control center) so KPP
     * renders its secondary chrome for that app instead of staying on the
     * home toolbar.  KPP itself maps to LEGACY_HOME as before. */
    FILE *f = fopen("/mnt/us/kpp/activeview", "r");
    if (f) {
        if (!fgets(buf, sizeof(buf), f)) { fclose(f); return "LEGACY_HOME"; }
        fclose(f);
        char *p = buf;
        while (*p == ' ' || *p == '\t') p++;
        size_t n = strlen(p);
        while (n && (p[n-1] == '\n' || p[n-1] == '\r' || p[n-1] == ' ')) p[--n] = 0;
        if (n && strcmp(p, "AUTO") != 0) return p;      /* fixed override */
        /* AUTO (or explicit AUTO value) -> fall through to mirror activeApp */
    }
    /* Mirror the real appmgrd activeApp via a root lipc call (cached 2 s). */
    static char app[96];
    static time_t app_t;
    time_t now = time(NULL);
    if (!app[0] || now - app_t >= 2) {
        app_t = now;
        FILE *pf = popen("LD_PRELOAD= lipc-get-prop com.lab126.appmgrd activeApp 2>/dev/null", "r");
        if (pf && fgets(app, sizeof(app), pf)) {
            size_t an = strlen(app);
            while (an && (app[an-1] == '\n' || app[an-1] == '\r' || app[an-1] == ' ')) app[--an] = 0;
            if (!an) strcpy(app, "LEGACY_HOME");
        } else {
            strcpy(app, "LEGACY_HOME");
        }
        if (pf) pclose(pf);
    }
    /* KPP is the foreground app (its own id or the legacy home booklet) */
    if (strstr(app, "KPPMainApp") || strstr(app, "booklet.home")) return "LEGACY_HOME";
    return app[0] ? app : "LEGACY_HOME";
}

/* 5.13.7+ appmgrd exposes `activeContext`; 5.12 does not, and 5.16 KPP
 * (KPPMainAppV2) reads it to learn the foreground app/view.  Without it V2
 * stays in "Initialising..." and never activates its own home view.
 * 5.16 context string format: "<layer>:<viewName>:<uri>". */
static const char *fake_active_context(void) {
    const char *env = getenv("KPP_ACTIVE_CONTEXT");
    if (env && env[0]) return env;
    return "KPP_HOME:0:app://com.lab126.KPPMainApp?view=KPP_HOME";
}

LIPCcode LipcGetStringProperty(LIPC *l, const char *s, const char *p, char **v) {
    static gets_t real;
    if (!real) real = (gets_t)dlsym(RTLD_NEXT, "LipcGetStringProperty");
    /* 5.16 appmgrd provides the real activeContext; pass it through so V2 can
     * learn when a Java app (reader/settings) is foreground and draw its
     * secondary chrome.  5.16 emits an empty view name (":0:app://...") which
     * crashes V2's parser, so prefix a view name when it is empty.
     * KPP_FAKE_ACTIVE_CONTEXT=<ctx> forces a fixed value. */
    if (eq(s,"com.lab126.chromebar") && eq(p,"lastChromeConfig")) {
        /* only feed the reader chrome while a book is actually foreground;
         * otherwise V2 would paint the reader toolbar on home/settings/etc */
        if (reader_foreground()) {
            const char *cfg = kpp_chrome_config();
            if (cfg) {
                if (v) *v = strdup(cfg);
                lgf("FAKE GETS chromebar/lastChromeConfig (%u bytes, reader fg)", (unsigned)strlen(cfg));
                return LIPC_OK;
            }
        } else {
            lgf("SKIP lastChromeConfig (not in reader)");
        }
    }
    if (eq(s,"com.lab126.appmgrd") && eq(p,"activeContext")) {
        const char *forced = getenv("KPP_FAKE_ACTIVE_CONTEXT");
        if (forced && forced[0]) {
            if (v) *v = strdup(forced);
            lgf("FAKE GETS appmgrd/activeContext -> %s (forced)", forced);
            return LIPC_OK;
        }
        char *raw = NULL;
        LIPCcode rc = real(l, s, p, &raw);
        if (rc != LIPC_OK || !raw) return rc;
        const char *ctx = raw;
        char buf[512];
        if (strstr(raw, "com.lab126.KPPMainApp")) {
            /* KPP itself is foreground: V2 only computes the 56px status-bar
             * inset (and the correct home chrome) for this exact URI form. */
            ctx = "KPP_HOME:0:app://com.lab126.KPPMainApp?view=KPP_HOME";
        } else if (ctx[0] == ':') {          /* other app with empty view name */
            snprintf(buf, sizeof(buf), "OTHER%s", ctx);
            ctx = buf;
        }
        lgf("TRACE activeContext raw=%s -> %s", raw, ctx);
        if (v) *v = strdup(ctx);
        free(raw);
        return LIPC_OK;
    }
    if (eq(s,"com.lab126.appmgrd") && eq(p,"activeView")) {
        const char *av = fake_active_view();
        if (v) *v = strdup(av);
        lgf("FAKE GETS appmgrd/activeView -> %s", av);
        return LIPC_OK;
    }
    /* ---- JunoStatusBarDriver (5.13.7) on 5.12 ---- */
    if (eq(s,"com.lab126.powerd") && eq(p,"battStateInfo")) {
        juno_refresh();
        if (v) *v = strdup(juno_batt_state[0] ? juno_batt_state : "{}");
        return LIPC_OK;
    }
    if (eq(s,"com.lab126.wifid") && eq(p,"signalStrength")) {
        juno_refresh();
        if (v) *v = strdup(juno_sig[0] ? juno_sig : "0");
        return LIPC_OK;
    }
    if (eq(s,"com.lab126.cmd") && eq(p,"activeInterface")) {
        juno_refresh();
        /* Juno compares against literal "wifi" (only wifi/none exist in the
         * lib) — "wlan" fell through to the connecting icon. */
        if (v) *v = strdup(eq(juno_cmstate,"CONNECTED") ? "wifi" : "none");
        return LIPC_OK;
    }
    LIPCcode r = real(l,s,p,v);
    if (r != 0) lgf("MISS GETS %s/%s rc=%d", s?s:"?", p?p:"?", r);
    return r;
}

LIPCcode LipcGetIntProperty(LIPC *l, const char *s, const char *p, int *v) {
    static geti_t real;
    if (!real) real = (geti_t)dlsym(RTLD_NEXT, "LipcGetIntProperty");
    if (eq(s,"com.lab126.kaf") && eq(p,"currentDisplayMode")) {
        if (v) *v = 0;
        lg("FAKE GETI kaf/currentDisplayMode -> 0");
        return LIPC_OK;
    }
    if (eq(s,"com.lab126.appmgrd") && eq(p,"backButtonState")) {
        if (v) *v = 0;
        lg("FAKE GETI appmgrd/backButtonState -> 0");
        return LIPC_OK;
    }
    /* ---- JunoStatusBarDriver (5.13.7) on 5.12 ---- */
    if (eq(s,"com.lab126.powerd") && eq(p,"batteryLevel")) {
        juno_refresh();
        int lv = juno_battery_level();
        static int last_lv = -1;
        if (v) *v = lv;
        if (lv != last_lv) { last_lv = lv; lgf("FAKE GETI powerd/batteryLevel -> %d", lv); }
        return LIPC_OK;
    }
    if (eq(s,"com.lab126.powerd") && eq(p,"isCharging")) {
        juno_refresh();
        int ch = juno_is_charging();
        static int last_ch = -1;
        if (v) *v = ch;
        if (ch != last_ch) { last_ch = ch; lgf("FAKE GETI powerd/isCharging -> %d", ch); }
        return LIPC_OK;
    }
    if (eq(s,"com.lab126.cmd") && eq(p,"wirelessEnable")) {
        juno_refresh();
        int on = eq(juno_cmstate,"CONNECTED");
        static int last_we = -1;
        if (v) *v = on;
        if (on != last_we) { last_we = on; lgf("FAKE GETI cmd/wirelessEnable -> %d", on); }
        return LIPC_OK;
    }
    if (eq(s,"com.lab126.wan") && eq(p,"serviceState")) {
        /* K7 has no WWAN; Juno logs "Received invalid wan service state" for
         * anything unusual, so return 0 (=disconnected) silently. */
        if (v) *v = 0;
        return LIPC_OK;
    }
    if (eq(s,"com.lab126.deviced") && eq(p,"usbaudioConnected")) {
        if (v) *v = 0;
        return LIPC_OK;
    }
    LIPCcode r = real(l,s,p,v);
    if (r != 0) lgf("MISS GETI %s/%s rc=%d", s?s:"?", p?p:"?", r);
    return r;
}

LIPCcode LipcSetIntProperty(LIPC *l, const char *s, const char *p, int val) {
    static seti_t real;
    if (!real) real = (seti_t)dlsym(RTLD_NEXT, "LipcSetIntProperty");
    if (eq(s,"com.lab126.chromebar") && eq(p,"replayChromeConfig")) {
        lgf("FAKE SETI chromebar/%s = %d", p, val);
        return LIPC_OK;
    }
    if (eq(s,"com.lab126.appmgrd") || eq(s,"com.lab126.KPPMainApp"))
        lgf("TRACE SETI %s/%s = %d", s, p?p:"?", val);

    /* 5.13.7 appmgrd has a `close` property (ask the current app to close);
     * 5.12 does not.  The KPP chrome X button (e.g. inside Goodreads) calls
     * appmgrd/close -> real set fails and nothing happens.  Fake success:
     * 5.12's equivalent is appmgrd `go` back to the legacy home. */
    /* 5.16 appmgrd handles close itself; do not rewrite it */
    if (0 && eq(s,"com.lab126.appmgrd") && eq(p,"close")) {
        lg("INTERCEPT appmgrd/close val=%d -> KPP go=back", val);
        char cmd[512];
        snprintf(cmd, sizeof(cmd),
                 "LD_PRELOAD= nohup lipc-set-prop com.lab126.KPPMainApp go back "
                 ">/dev/null 2>&1 &");
        system(cmd);
        return LIPC_OK;
    }

    LIPCcode r = real(l,s,p,val);
    if (r != 0) lg("MISS SETI %s/%s rc=%d", s?s:"?", p?p:"?", r);
    return r;
}

LIPCcode LipcSetStringProperty(LIPC *l, const char *s, const char *p, const char *val) {
    static sets_t real;
    if (!real) real = (sets_t)dlsym(RTLD_NEXT, "LipcSetStringProperty");
    if (eq(s,"com.lab126.chromebar") && (eq(p,"lastChromeConfig") || eq(p,"replayChromeConfig"))) {
        lgf("FAKE SETS chromebar/%s", p);
        return LIPC_OK;
    }

    /* trace every appmgrd/KPP property write: this is how V2 asks the system
     * to open a book / switch apps */
    if (eq(s,"com.lab126.appmgrd") || eq(s,"com.lab126.KPPMainApp"))
        lgf("TRACE SETS %s/%s = %s", s, p?p:"?", val?val:"(null)");

    /* 5.13.7 appmgrd has seekBackToView/startView; 5.12 does not.  KPP uses
     * them to switch the legacy (Java) app between Home and Library.  Pretend
     * success and drive the legacy home ourselves with its own `go` property,
     * so KPP's own bottom-bar tap handler completes and updates its UI. */
    if (eq(s,"com.lab126.appmgrd") && (eq(p,"seekBackToView") || eq(p,"startView"))) {
        const char *uri = val ? strstr(val, "app://") : NULL;
        lg("INTERCEPT appmgrd/%s value=%s uri=%s", p, val?val:"(null)", uri?uri:"(none)");
        if (uri) {
            char cmd[1024];
            snprintf(cmd, sizeof(cmd),
                     "LD_PRELOAD= nohup /mnt/us/kpp/KPP_Action.sh '%s' >/dev/null 2>&1 &", uri);
            system(cmd);
        }
        return LIPC_OK;
    }

    LIPCcode r = real(l,s,p,val);
    /* KPP's chromebar rejects configurePillState from uid 9000 (javausers) on
     * 5.12 — Error 11 — while root lipc-set-prop succeeds. Juno (uid 9000)
     * taps the pill widget and calls exactly this; re-issue via root shell. */
    if (r != 0 && eq(s,"com.lab126.kppchromebar") && eq(p,"configurePillState")) {
        lg("INTERCEPT kppchromebar/configurePillState rc=%d val=%s -> root re-issue", r, val?val:"?");
        if (val) {
            char cmd[512];
            snprintf(cmd, sizeof(cmd),
                     "LD_PRELOAD= nohup lipc-set-prop com.lab126.kppchromebar "
                     "configurePillState '%s' >/dev/null 2>&1 &", val);
            system(cmd);
        }
        return LIPC_OK;
    }
    if (r != 0) lg("MISS SETS %s/%s rc=%d", s?s:"?", p?p:"?", r);
    return r;
}

/* ---------------------------------------------------------------------------
 * 5.16 KPPMainAppV2 compat: 5.16's libappmgr emits appStateChange with a
 * 4-field payload (%s%s%d%s: appId, state, value, viewName).  5.12's
 * libappmgr emits only %s:%s (no viewName).  V2 parses the event and rejects
 * it without viewName ("Context string is not in the expected format"), so
 * its content window is never created.  We wrap 5.12's send_state_event and
 * append a viewName field (empty string is accepted by the parser).
 * ------------------------------------------------------------------------ */
typedef int (*sse_t)(const char *fmt, ...);
static sse_t real_sse;
int send_state_event(const char *proc, const char *state, int val, const char *view) {
    if (!real_sse) real_sse = (sse_t)dlsym(RTLD_NEXT, "send_state_event");
    if (!real_sse) return -1;
    /* If called with 3 args from old code paths the 4th may be garbage; pass
     * a stable empty viewName to satisfy 5.16-style consumers. */
    const char *v = (view && view[0]) ? view : "";
    lgf("STATE-EVENT %s %s %d view=%s", proc ? proc : "?", state ? state : "?", val, v);
    return real_sse(proc, state, val, v);
}
