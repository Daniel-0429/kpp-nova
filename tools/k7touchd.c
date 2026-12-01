/*
 * k7touchd.c - bottom-bar touch daemon for Kindle 7 (i.MX6SL, Linux 3.0.35)
 *
 * Target device: name "zforce2", /dev/input/event1
 *   EV  = SYN|KEY|ABS
 *   KEY = BTN_TOOL_FINGER, BTN_TOUCH, BTN_TOOL_DOUBLETAP, BTN_TOOL_TRIPLETAP
 *   ABS = ABS_MT_SLOT, ABS_MT_POSITION_X, ABS_MT_POSITION_Y, ABS_MT_TRACKING_ID
 *         (MT protocol B; no ABS_X/ABS_Y, no pressure axes)
 *
 * What it does
 *   Watches event1.  A contact whose first reported position is inside the
 *   KPP bottom bar (screen y >= --bottom-y, default 710 of 800) is treated as
 *   a bottom-bar tap and --bottom-cmd is executed (fork+exec, never blocks the
 *   input loop).  Everything is driven from SYN_REPORT boundaries, so a frame
 *   is always handled as a whole.
 *
 * Modes
 *   default   listener.  The real event stream is untouched; the old Java UI
 *             still receives the tap.  Pair with an X input-shape clip on the
 *             old home window (tools/xshapeclip) to avoid a duplicate action.
 *
 *   --grab    EVIOCGRAB event1 and re-emit everything on a uinput device
 *             ("k7touchd-virtual"), except contacts born in the bottom bar.
 *             The virtual device copies every capability and abs range from
 *             the real device.  If forwarding ever fails, the grab is
 *             released immediately so the real touchscreen keeps working.
 *
 * Safety
 *   EVIOCGRAB is owned by the file descriptor: the kernel drops it when the
 *   process exits for any reason, including SIGKILL.  A uinput device is
 *   destroyed when its fd is closed.  --grab therefore cannot permanently
 *   break touch, but while it runs the old X server may not see the virtual
 *   device (Kindle xorg.conf usually names /dev/input/event1 explicitly).
 *
 * Build (see also tools/Makefile):
 *   zig cc -target arm-linux-musleabi -static -O2 -Wall -Wextra \
 *          -o k7touchd k7touchd.c
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define MAX_SLOTS   16
#define MAX_ACODES  16
#define DEFAULT_DEV "/dev/input/event1"
#define DEFAULT_LOG "/mnt/us/kpp/touch.log"
#define VIRT_NAME   "k7touchd-virtual"

#define NBITS(x) (((x) + 7) / 8)

/* ------------------------------------------------------------------ */
/* logging                                                            */
/* ------------------------------------------------------------------ */

static int g_logfd = 2;
static const char *g_logpath = DEFAULT_LOG;
static volatile sig_atomic_t g_stop;

static void logmsg(const char *fmt, ...)
{
    char buf[640];
    struct timespec ts;
    struct tm tm;
    int n = 0;
    va_list ap;

    clock_gettime(CLOCK_REALTIME, &ts);
    localtime_r(&ts.tv_sec, &tm);
    n = snprintf(buf, sizeof buf, "[%02d:%02d:%02d.%03ld] ",
                 tm.tm_hour, tm.tm_min, tm.tm_sec, ts.tv_nsec / 1000000L);

    va_start(ap, fmt);
    n += vsnprintf(buf + n, sizeof buf - (size_t)n, fmt, ap);
    va_end(ap);

    if (n < 0)
        return;
    if ((size_t)n > sizeof buf - 2)
        n = (int)sizeof buf - 2;
    buf[n++] = '\n';
    (void)!write(g_logfd, buf, (size_t)n);
}

static int64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000L;
}

static void ensure_parent_dir(const char *path)
{
    char tmp[256];
    char *p, *slash;
    size_t len = strlen(path);

    if (len == 0 || len >= sizeof tmp)
        return;
    memcpy(tmp, path, len + 1);
    slash = strrchr(tmp, '/');
    if (!slash || slash == tmp)
        return;
    *slash = '\0';

    for (p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            (void)mkdir(tmp, 0755);
            *p = '/';
        }
    }
    (void)mkdir(tmp, 0755);
}

/* ------------------------------------------------------------------ */
/* names (only what this hardware reports)                            */
/* ------------------------------------------------------------------ */

static const char *evname(uint16_t t)
{
    switch (t) {
    case EV_SYN: return "SYN";
    case EV_KEY: return "KEY";
    case EV_ABS: return "ABS";
    case EV_REL: return "REL";
    case EV_MSC: return "MSC";
    case EV_SW:  return "SW";
    case EV_LED: return "LED";
    default:     return "?";
    }
}

static const char *absname(uint16_t c)
{
    switch (c) {
    case ABS_X:               return "ABS_X";
    case ABS_Y:               return "ABS_Y";
    case ABS_PRESSURE:        return "ABS_PRESSURE";
    case ABS_MT_SLOT:         return "ABS_MT_SLOT";
    case ABS_MT_TOUCH_MAJOR:  return "ABS_MT_TOUCH_MAJOR";
    case ABS_MT_TOUCH_MINOR:  return "ABS_MT_TOUCH_MINOR";
    case ABS_MT_ORIENTATION:  return "ABS_MT_ORIENTATION";
    case ABS_MT_POSITION_X:   return "ABS_MT_POSITION_X";
    case ABS_MT_POSITION_Y:   return "ABS_MT_POSITION_Y";
    case ABS_MT_TOOL_TYPE:    return "ABS_MT_TOOL_TYPE";
    case ABS_MT_TRACKING_ID:  return "ABS_MT_TRACKING_ID";
    case ABS_MT_PRESSURE:     return "ABS_MT_PRESSURE";
    default:                  return "?";
    }
}

static const char *keyname(uint16_t c)
{
    switch (c) {
    case BTN_TOUCH:            return "BTN_TOUCH";
    case BTN_TOOL_FINGER:      return "BTN_TOOL_FINGER";
    case BTN_TOOL_DOUBLETAP:   return "BTN_TOOL_DOUBLETAP";
    case BTN_TOOL_TRIPLETAP:   return "BTN_TOOL_TRIPLETAP";
    case BTN_TOOL_QUADTAP:     return "BTN_TOOL_QUADTAP";
    default:                   return "?";
    }
}

static const char *synname(uint16_t c)
{
    switch (c) {
    case SYN_REPORT:  return "SYN_REPORT";
    case SYN_CONFIG:  return "SYN_CONFIG";
    case SYN_DROPPED: return "SYN_DROPPED";
    default:          return "?";
    }
}

static int has_bit(const uint8_t *bm, int bit)
{
    return (bm[bit >> 3] >> (bit & 7)) & 1;
}

/* ------------------------------------------------------------------ */
/* state                                                              */
/* ------------------------------------------------------------------ */

struct slot {
    int32_t val[MAX_ACODES];   /* last value per tracked abs code      */
    uint8_t chg[MAX_ACODES];   /* changed in the current frame         */
    uint8_t seen_x, seen_y;
    int active;                /* tracking id >= 0                     */
    int classified;            /* birth position evaluated             */
    int suppressed;            /* belongs to the bottom bar            */
    int emitted;               /* announced on the virtual device      */
    int32_t announced_id;      /* tracking id currently announced      */
    int have_pos;
    int frame_dirty;
    int released;              /* release seen in the current frame    */
};

struct dev {
    int fd;
    int uifd;
    int want_grab;
    int grab;
    int dump;

    const char *cmd;
    const char *dev_path;
    int trigger_up;
    int bottom_y_screen;
    int screen_h;
    int raw_bottom_y;
    int thr;
    int debounce_ms;
    int64_t last_cmd_ms;

    char name[80];
    uint8_t evbits[NBITS(EV_CNT)];
    uint8_t keybits[NBITS(KEY_CNT)];
    uint8_t absbits[NBITS(ABS_CNT)];
    uint8_t relbits[NBITS(REL_CNT)];
    uint8_t mscbits[NBITS(MSC_CNT)];
    uint8_t swbits[NBITS(SW_CNT)];
    uint8_t ledbits[NBITS(LED_CNT)];

    uint16_t acodes[MAX_ACODES];
    struct input_absinfo ainfo[MAX_ACODES];
    int nacodes;
    int ix_x, ix_y, ix_id;
    int have_slot_axis;
    int mtb;
    int nslots;
    int cur_slot;
    int out_slot;
    int out_touch;
    int out_finger, out_double, out_triple;
    int any_emit;
    int warned_slot;
    int warned_key;
    int warned_axis;
    int has_btn_touch, has_btn_finger, has_btn_double, has_btn_triple;

    struct slot slots[MAX_SLOTS];
};

/* ------------------------------------------------------------------ */
/* uinput                                                             */
/* ------------------------------------------------------------------ */

static void teardown_uinput(struct dev *d, int ungrab);

static int u_write_raw(struct dev *d, uint16_t type, uint16_t code, int32_t value)
{
    struct input_event ev;
    int i;

    if (d->uifd < 0)
        return -1;

    memset(&ev, 0, sizeof ev);
    ev.type = type;
    ev.code = code;
    ev.value = value;

    for (i = 0; i < 50; i++) {
        ssize_t n = write(d->uifd, &ev, sizeof ev);
        if (n == (ssize_t)sizeof ev)
            return 0;
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) {
            usleep(1000);
            continue;
        }
        return -1;
    }
    return -1;
}

static void u_write(struct dev *d, uint16_t type, uint16_t code, int32_t value)
{
    if (d->uifd < 0)
        return;
    if (u_write_raw(d, type, code, value) < 0) {
        logmsg("uinput write failed (type=%u code=%u): %s -- releasing grab",
               type, code, strerror(errno));
        teardown_uinput(d, 1);
        return;
    }
    d->any_emit = 1;
}

static void u_slot(struct dev *d, int s)
{
    if (!d->have_slot_axis || d->out_slot == s)
        return;
    u_write(d, EV_ABS, ABS_MT_SLOT, s);
    if (d->uifd >= 0)
        d->out_slot = s;
}

static int uinput_create(struct dev *d)
{
    struct uinput_user_dev uud;
    struct input_id id;
    int fd, i;

    fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0)
        fd = open("/dev/input/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0) {
        logmsg("open /dev/uinput: %s (is the uinput module loaded?)", strerror(errno));
        return -1;
    }

    for (i = 0; i < EV_CNT; i++)
        if (has_bit(d->evbits, i) && i != EV_SYN && i != EV_REP)
            (void)ioctl(fd, UI_SET_EVBIT, i);
    for (i = 0; i < KEY_CNT; i++)
        if (has_bit(d->keybits, i))
            (void)ioctl(fd, UI_SET_KEYBIT, i);
    for (i = 0; i < REL_CNT; i++)
        if (has_bit(d->relbits, i))
            (void)ioctl(fd, UI_SET_RELBIT, i);
    for (i = 0; i < ABS_CNT; i++)
        if (has_bit(d->absbits, i))
            (void)ioctl(fd, UI_SET_ABSBIT, i);
    for (i = 0; i < MSC_CNT; i++)
        if (has_bit(d->mscbits, i))
            (void)ioctl(fd, UI_SET_MSCBIT, i);
    for (i = 0; i < SW_CNT; i++)
        if (has_bit(d->swbits, i))
            (void)ioctl(fd, UI_SET_SWBIT, i);
    for (i = 0; i < LED_CNT; i++)
        if (has_bit(d->ledbits, i))
            (void)ioctl(fd, UI_SET_LEDBIT, i);

    /*
     * Linux 3.0 has no UI_ABS_SETUP, so the legacy uinput_user_dev write()
     * path is the only way to give the virtual device the same ranges.
     */
    memset(&uud, 0, sizeof uud);
    snprintf(uud.name, sizeof uud.name, "%s", VIRT_NAME);
    if (ioctl(d->fd, EVIOCGID, &id) == 0) {
        uud.id = id;
    } else {
        uud.id.bustype = BUS_VIRTUAL;
        uud.id.vendor = 0x0001;
        uud.id.product = 0x0001;
        uud.id.version = 1;
    }

    for (i = 0; i < ABS_CNT; i++) {
        struct input_absinfo ai;
        if (!has_bit(d->absbits, i))
            continue;
        if (ioctl(d->fd, EVIOCGABS(i), &ai) == 0) {
            uud.absmin[i] = ai.minimum;
            uud.absmax[i] = ai.maximum;
            uud.absfuzz[i] = ai.fuzz;
            uud.absflat[i] = ai.flat;
        }
    }
    if (d->have_slot_axis) {
        uud.absmin[ABS_MT_SLOT] = 0;
        uud.absmax[ABS_MT_SLOT] = d->nslots - 1;
    }

    if (write(fd, &uud, sizeof uud) != (ssize_t)sizeof uud) {
        logmsg("uinput write(uinput_user_dev): %s", strerror(errno));
        close(fd);
        return -1;
    }
    if (ioctl(fd, UI_DEV_CREATE) < 0) {
        logmsg("UI_DEV_CREATE: %s", strerror(errno));
        close(fd);
        return -1;
    }

    d->uifd = fd;
    d->out_slot = -1;
    return 0;
}

static void log_uinput_node(void)
{
    char path[64], name[80];
    int i;

    for (i = 0; i < 32; i++) {
        int fd;
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0)
            continue;
        memset(name, 0, sizeof name);
        if (ioctl(fd, EVIOCGNAME(sizeof name - 1), name) > 0 &&
            strcmp(name, VIRT_NAME) == 0) {
            logmsg("virtual device node: %s", path);
            close(fd);
            return;
        }
        close(fd);
    }
    logmsg("virtual device node not found (check /proc/bus/input/devices)");
}

static void teardown_uinput(struct dev *d, int ungrab)
{
    int s;

    if (d->uifd >= 0) {
        /* best effort: release every announced contact */
        for (s = 0; s < d->nslots; s++) {
            if (!d->slots[s].emitted)
                continue;
            if (d->have_slot_axis)
                (void)u_write_raw(d, EV_ABS, ABS_MT_SLOT, s);
            if (d->ix_id >= 0)
                (void)u_write_raw(d, EV_ABS, ABS_MT_TRACKING_ID, -1);
            d->slots[s].emitted = 0;
        }
        if (d->has_btn_touch && d->out_touch)
            (void)u_write_raw(d, EV_KEY, BTN_TOUCH, 0);
        (void)u_write_raw(d, EV_SYN, SYN_REPORT, 0);

        (void)ioctl(d->uifd, UI_DEV_DESTROY);
        close(d->uifd);
        d->uifd = -1;
        d->out_slot = -1;
        d->out_touch = 0;
        d->out_finger = d->out_double = d->out_triple = 0;
        d->any_emit = 0;
    }

    /*
     * Also runs when uinput setup failed: a grab must never outlive the
     * forwarding path, otherwise the real touchscreen would stay silent.
     */
    if (ungrab && d->grab) {
        (void)ioctl(d->fd, EVIOCGRAB, 0);
        d->grab = 0;
        logmsg("EVIOCGRAB released, real touchscreen restored");
    }
}

/* ------------------------------------------------------------------ */
/* device setup                                                       */
/* ------------------------------------------------------------------ */

static int read_caps(struct dev *d)
{
    memset(d->name, 0, sizeof d->name);
    if (ioctl(d->fd, EVIOCGNAME(sizeof d->name - 1), d->name) < 0)
        snprintf(d->name, sizeof d->name, "(unknown)");

    if (ioctl(d->fd, EVIOCGBIT(0, sizeof d->evbits), d->evbits) < 0)
        return -1;
    memset(d->keybits, 0, sizeof d->keybits);
    memset(d->absbits, 0, sizeof d->absbits);
    memset(d->relbits, 0, sizeof d->relbits);
    memset(d->mscbits, 0, sizeof d->mscbits);
    memset(d->swbits, 0, sizeof d->swbits);
    memset(d->ledbits, 0, sizeof d->ledbits);

    (void)ioctl(d->fd, EVIOCGBIT(EV_KEY, sizeof d->keybits), d->keybits);
    (void)ioctl(d->fd, EVIOCGBIT(EV_ABS, sizeof d->absbits), d->absbits);
    (void)ioctl(d->fd, EVIOCGBIT(EV_REL, sizeof d->relbits), d->relbits);
    (void)ioctl(d->fd, EVIOCGBIT(EV_MSC, sizeof d->mscbits), d->mscbits);
    (void)ioctl(d->fd, EVIOCGBIT(EV_SW, sizeof d->swbits), d->swbits);
    (void)ioctl(d->fd, EVIOCGBIT(EV_LED, sizeof d->ledbits), d->ledbits);
    return 0;
}

static int acode_index(const struct dev *d, uint16_t code)
{
    int i;
    for (i = 0; i < d->nacodes; i++)
        if (d->acodes[i] == code)
            return i;
    return -1;
}

static void build_abs_model(struct dev *d)
{
    int code;

    d->nacodes = 0;
    d->ix_x = d->ix_y = d->ix_id = -1;
    d->have_slot_axis = has_bit(d->absbits, ABS_MT_SLOT);

    for (code = 0; code < ABS_CNT; code++) {
        int tracked;

        if (!has_bit(d->absbits, code))
            continue;
        tracked = (code == ABS_X || code == ABS_Y || code == ABS_PRESSURE ||
                   (code >= ABS_MT_TOUCH_MAJOR && code <= ABS_MT_TOOL_Y));
        if (!tracked || code == ABS_MT_SLOT)
            continue;
        if (d->nacodes >= MAX_ACODES) {
            logmsg("more than %d abs axes, ignoring the rest", MAX_ACODES);
            break;
        }
        d->acodes[d->nacodes] = (uint16_t)code;
        memset(&d->ainfo[d->nacodes], 0, sizeof d->ainfo[0]);
        if (ioctl(d->fd, EVIOCGABS(code), &d->ainfo[d->nacodes]) < 0)
            logmsg("EVIOCGABS(%s): %s", absname((uint16_t)code), strerror(errno));
        d->nacodes++;
    }

    d->ix_x = acode_index(d, ABS_MT_POSITION_X);
    if (d->ix_x < 0)
        d->ix_x = acode_index(d, ABS_X);
    d->ix_y = acode_index(d, ABS_MT_POSITION_Y);
    if (d->ix_y < 0)
        d->ix_y = acode_index(d, ABS_Y);
    d->ix_id = acode_index(d, ABS_MT_TRACKING_ID);

    d->mtb = d->have_slot_axis && d->ix_id >= 0 && d->ix_x >= 0 && d->ix_y >= 0;

    d->nslots = 1;
    if (d->have_slot_axis) {
        struct input_absinfo ai;
        if (ioctl(d->fd, EVIOCGABS(ABS_MT_SLOT), &ai) == 0 && ai.maximum >= 0)
            d->nslots = ai.maximum + 1;
        if (d->nslots > MAX_SLOTS)
            d->nslots = MAX_SLOTS;
        if (d->nslots < 1)
            d->nslots = 1;
    }

    d->has_btn_touch = (int)has_bit(d->keybits, BTN_TOUCH);
    d->has_btn_finger = (int)has_bit(d->keybits, BTN_TOOL_FINGER);
    d->has_btn_double = (int)has_bit(d->keybits, BTN_TOOL_DOUBLETAP);
    d->has_btn_triple = (int)has_bit(d->keybits, BTN_TOOL_TRIPLETAP);
}

static int compute_threshold(struct dev *d)
{
    const struct input_absinfo *ai;
    long span, dev;

    if (d->raw_bottom_y >= 0)
        return d->raw_bottom_y;
    if (d->ix_y < 0 || d->screen_h <= 1)
        return d->bottom_y_screen;

    ai = &d->ainfo[d->ix_y];
    span = (long)ai->maximum - (long)ai->minimum;
    if (span <= 0)
        return d->bottom_y_screen;

    /* screen y in [0, screen_h) maps linearly onto [min, max] */
    dev = (long)ai->minimum +
          ((long)d->bottom_y_screen * (span + 1) + d->screen_h / 2) / d->screen_h;
    if (dev < ai->minimum)
        dev = ai->minimum;
    if (dev > ai->maximum)
        dev = ai->maximum;
    return (int)dev;
}

static void log_caps(struct dev *d)
{
    int i;

    logmsg("device: %s", d->name);
    logmsg("EV=%s%s%s%s%s%s%s%s", has_bit(d->evbits, EV_SYN) ? "SYN " : "",
           has_bit(d->evbits, EV_KEY) ? "KEY " : "",
           has_bit(d->evbits, EV_ABS) ? "ABS " : "",
           has_bit(d->evbits, EV_REL) ? "REL " : "",
           has_bit(d->evbits, EV_MSC) ? "MSC " : "",
           has_bit(d->evbits, EV_SW) ? "SW " : "",
           has_bit(d->evbits, EV_LED) ? "LED " : "",
           has_bit(d->evbits, EV_FF) ? "FF " : "");

    for (i = 0; i < d->nacodes; i++) {
        const struct input_absinfo *ai = &d->ainfo[i];
        logmsg("abs %-20s code=0x%02x min=%d max=%d fuzz=%d flat=%d",
               absname(d->acodes[i]), d->acodes[i],
               ai->minimum, ai->maximum, ai->fuzz, ai->flat);
    }
    logmsg("protocol: %s (slots=%d, ABS_MT_SLOT=%d, TRACKING_ID=%d)",
           d->mtb ? "MT-B" : "single-touch/unknown", d->nslots,
           d->have_slot_axis, d->ix_id >= 0);
    logmsg("buttons: BTN_TOUCH=%d FINGER=%d DOUBLETAP=%d TRIPLETAP=%d",
           d->has_btn_touch, d->has_btn_finger, d->has_btn_double,
           d->has_btn_triple);
    logmsg("bottom bar: screen y>=%d of %d -> abs y>=%d", d->bottom_y_screen,
           d->screen_h, d->thr);
}

/* ------------------------------------------------------------------ */
/* event processing                                                   */
/* ------------------------------------------------------------------ */

static int32_t slot_x(const struct dev *d, int s)
{
    return d->ix_x >= 0 ? d->slots[s].val[d->ix_x] : 0;
}

static int32_t slot_y(const struct dev *d, int s)
{
    return d->ix_y >= 0 ? d->slots[s].val[d->ix_y] : 0;
}

static void dump_event(struct dev *d, const struct input_event *ev)
{
    const char *name = NULL;

    if (ev->type == EV_ABS)
        name = absname(ev->code);
    else if (ev->type == EV_KEY)
        name = keyname(ev->code);
    else if (ev->type == EV_SYN)
        name = synname(ev->code);

    printf("%ld.%06ld %s(%u) code=0x%03x(%s) value=%d slot=%d\n",
           (long)ev->input_event_sec, (long)ev->input_event_usec, evname(ev->type),
           ev->type, ev->code, name ? name : "?", ev->value, d->cur_slot);
}

static void dump_slots(struct dev *d)
{
    int s;

    for (s = 0; s < d->nslots; s++) {
        struct slot *sl = &d->slots[s];
        if (!sl->active && !sl->frame_dirty && !sl->released)
            continue;
        printf("  slot %d: active=%d trk=%d x=%d y=%d cls=%d supp=%d emitted=%d\n",
               s, sl->active, d->ix_id >= 0 ? sl->val[d->ix_id] : -1,
               slot_x(d, s), slot_y(d, s), sl->classified, sl->suppressed,
               sl->emitted);
    }
}

static void mark_new_contact(struct slot *sl)
{
    sl->active = 1;
    sl->classified = 0;
    sl->suppressed = 0;
    /*
     * Position flags are intentionally not cleared here: some drivers send
     * X/Y before TRACKING_ID, and those coordinates belong to this contact.
     * They are cleared on release instead.
     *
     * Do not touch sl->emitted / sl->announced_id here either: if the driver
     * starts a new contact without sending -1 first, emit_frame() must still
     * release the contact that the virtual device currently knows about.
     */
}

static void feed(struct dev *d, const struct input_event *ev)
{
    int s = d->cur_slot;
    int idx;

    if (d->dump)
        dump_event(d, ev);

    if (ev->type == EV_KEY) {
        if (ev->code == BTN_TOUCH && !d->mtb && s == 0) {
            /*
             * Fallback for a device without MT: BTN_TOUCH is the contact
             * lifecycle.  Not used by zforce2, which is MT-B.
             */
            if (ev->value) {
                if (!d->slots[0].active)
                    mark_new_contact(&d->slots[0]);
                d->slots[0].frame_dirty = 1;
            } else if (d->slots[0].active) {
                d->slots[0].active = 0;
                d->slots[0].released = 1;
                d->slots[0].frame_dirty = 1;
            }
            return;
        }
        /* these are recomputed from the visible contacts in grab mode */
        if (ev->code == BTN_TOUCH || ev->code == BTN_TOOL_FINGER ||
            ev->code == BTN_TOOL_DOUBLETAP || ev->code == BTN_TOOL_TRIPLETAP ||
            ev->code == BTN_TOOL_QUADTAP)
            return;
        if (!d->warned_key) {
            logmsg("ignoring unexpected EV_KEY code=0x%x value=%d", ev->code,
                   ev->value);
            d->warned_key = 1;
        }
        return;
    }

    if (ev->type != EV_ABS)
        return;

    if (ev->code == ABS_MT_SLOT) {
        int v = ev->value;
        if (v < 0)
            v = 0;
        if (v >= d->nslots) {
            if (!d->warned_slot) {
                logmsg("ABS_MT_SLOT=%d beyond nslots=%d, clamping",
                       ev->value, d->nslots);
                d->warned_slot = 1;
            }
            v = d->nslots - 1;
        }
        d->cur_slot = v;
        return;
    }

    idx = acode_index(d, ev->code);
    if (idx < 0) {
        if (!d->warned_axis) {
            logmsg("ignoring ABS code 0x%x (not modelled)", ev->code);
            d->warned_axis = 1;
        }
        return;
    }

    if (ev->code == ABS_MT_TRACKING_ID) {
        struct slot *sl = &d->slots[s];

        if (ev->value < 0) {
            if (sl->active) {
                sl->active = 0;
                sl->released = 1;
                sl->frame_dirty = 1;
            }
            /* the next contact must report its own position */
            sl->have_pos = 0;
            sl->seen_x = 0;
            sl->seen_y = 0;
            sl->val[idx] = -1;
            sl->chg[idx] = 1;
            return;
        }
        if (!sl->active || sl->val[idx] != ev->value) {
            mark_new_contact(sl);
            sl->val[idx] = ev->value;
            sl->chg[idx] = 1;
            sl->frame_dirty = 1;
        }
        /* a repeated tracking id is not a state change */
        return;
    }

    {
        struct slot *sl = &d->slots[s];

        sl->val[idx] = ev->value;
        sl->chg[idx] = 1;
        sl->frame_dirty = 1;

        if (idx == d->ix_x) {
            sl->seen_x = 1;
            if (sl->seen_y)
                sl->have_pos = 1;
        } else if (idx == d->ix_y) {
            sl->seen_y = 1;
            if (sl->seen_x)
                sl->have_pos = 1;
        }
    }
}

static void do_trigger(struct dev *d, int s, const char *why);

static void emit_frame(struct dev *d)
{
    int s;

    for (s = 0; s < d->nslots; s++) {
        struct slot *sl = &d->slots[s];
        int i;

        if (!sl->frame_dirty)
            continue;

        /* no position yet: keep the whole change pending */
        if (sl->active && !sl->classified)
            continue;

        if (sl->suppressed) {
            memset(sl->chg, 0, sizeof sl->chg);
            sl->frame_dirty = 0;
            continue;
        }

        if (sl->active) {
            u_slot(d, s);
            /*
             * A new tracking id without an intervening -1 is a driver quirk.
             * Release the announced contact first so the old one cannot stay
             * stuck on the virtual device.
             */
            if (sl->emitted && d->ix_id >= 0 &&
                sl->announced_id != sl->val[d->ix_id]) {
                u_write(d, EV_ABS, ABS_MT_TRACKING_ID, -1);
                sl->emitted = 0;
            }
            if (!sl->emitted) {
                if (d->ix_id >= 0) {
                    u_write(d, EV_ABS, ABS_MT_TRACKING_ID, sl->val[d->ix_id]);
                    sl->announced_id = sl->val[d->ix_id];
                }
                for (i = 0; i < d->nacodes; i++) {
                    if (i == d->ix_id)
                        continue;
                    /* a fresh contact needs a full position */
                    if (i != d->ix_x && i != d->ix_y && !sl->chg[i])
                        continue;
                    u_write(d, EV_ABS, d->acodes[i], sl->val[i]);
                }
                sl->emitted = 1;
            } else {
                for (i = 0; i < d->nacodes; i++)
                    if (sl->chg[i])
                        u_write(d, EV_ABS, d->acodes[i], sl->val[i]);
            }
        } else if (sl->emitted) {
            u_slot(d, s);
            if (d->ix_id >= 0)
                u_write(d, EV_ABS, ABS_MT_TRACKING_ID, -1);
            sl->emitted = 0;
        }

        memset(sl->chg, 0, sizeof sl->chg);
        sl->frame_dirty = 0;
    }

    /*
     * BTN_TOUCH and the tool buttons are global, so recompute them from what
     * the virtual device actually believes (emitted contacts only).
     */
    {
        int fingers = 0;
        int want;

        for (s = 0; s < d->nslots; s++)
            if (d->slots[s].emitted)
                fingers++;

        want = fingers > 0;
        if (d->has_btn_touch && want != d->out_touch) {
            u_write(d, EV_KEY, BTN_TOUCH, want);
            if (d->uifd >= 0)
                d->out_touch = want;
        }

        if (d->has_btn_finger) {
            int w = (fingers == 1);
            if (w != d->out_finger) {
                u_write(d, EV_KEY, BTN_TOOL_FINGER, w);
                if (d->uifd >= 0)
                    d->out_finger = w;
            }
        }
        if (d->has_btn_double) {
            int w = (fingers == 2);
            if (w != d->out_double) {
                u_write(d, EV_KEY, BTN_TOOL_DOUBLETAP, w);
                if (d->uifd >= 0)
                    d->out_double = w;
            }
        }
        if (d->has_btn_triple) {
            int w = (fingers >= 3);
            if (w != d->out_triple) {
                u_write(d, EV_KEY, BTN_TOOL_TRIPLETAP, w);
                if (d->uifd >= 0)
                    d->out_triple = w;
            }
        }
    }

    if (d->any_emit) {
        if (u_write_raw(d, EV_SYN, SYN_REPORT, 0) < 0) {
            logmsg("uinput SYN_REPORT failed: %s -- releasing grab", strerror(errno));
            teardown_uinput(d, 1);
        }
        d->any_emit = 0;
    }
}

static void process_frame(struct dev *d)
{
    int s;
    int bottom_slot = -1;

    /* 1. classify contacts that were born this frame */
    for (s = 0; s < d->nslots; s++) {
        struct slot *sl = &d->slots[s];

        if (!sl->active || sl->classified || !sl->have_pos)
            continue;

        sl->classified = 1;
        sl->suppressed = (slot_y(d, s) >= d->thr);

        if (d->dump)
            printf("  [classify] slot=%d x=%d y=%d thr=%d -> %s\n", s,
                   slot_x(d, s), slot_y(d, s), d->thr,
                   sl->suppressed ? "BOTTOM" : "pass");

        if (sl->suppressed && bottom_slot < 0)
            bottom_slot = s;
    }

    /* 2. a tap starts in the bottom bar: act immediately (default) */
    if (bottom_slot >= 0 && !d->trigger_up)
        do_trigger(d, bottom_slot, "down");

    /* 3. forwarding (only in --grab mode) */
    if (d->grab && d->uifd >= 0)
        emit_frame(d);

    /* 4. optional: act on release, only if it is still a bottom-bar tap */
    if (d->trigger_up) {
        for (s = 0; s < d->nslots; s++) {
            struct slot *sl = &d->slots[s];
            if (!sl->released)
                continue;
            if (sl->classified && sl->suppressed && slot_y(d, s) >= d->thr)
                do_trigger(d, s, "up");
        }
    }

    if (d->dump)
        dump_slots(d);

    for (s = 0; s < d->nslots; s++)
        d->slots[s].released = 0;
}

/* ------------------------------------------------------------------ */
/* command execution                                                  */
/* ------------------------------------------------------------------ */

static void substitute(const char *in, char *out, size_t outsz,
                       int32_t x, int32_t y, int s)
{
    size_t o = 0;
    size_t i = 0;

    while (in[i] && o + 16 < outsz) {
        if (in[i] == '%') {
            char num[16];
            const char *rep = NULL;
            size_t used = 0;

            if (strncmp(in + i, "%slot", 5) == 0) {
                snprintf(num, sizeof num, "%d", s);
                rep = num;
                used = 5;
            } else if (strncmp(in + i, "%x", 2) == 0) {
                snprintf(num, sizeof num, "%d", x);
                rep = num;
                used = 2;
            } else if (strncmp(in + i, "%y", 2) == 0) {
                snprintf(num, sizeof num, "%d", y);
                rep = num;
                used = 2;
            }
            if (rep) {
                const char *p;
                for (p = rep; *p && o + 1 < outsz; p++)
                    out[o++] = *p;
                i += used;
                continue;
            }
        }
        out[o++] = in[i++];
    }
    out[o] = '\0';
}

static void spawn_cmd(struct dev *d, int s, int32_t x, int32_t y)
{
    char cmd[1024];
    pid_t pid;

    substitute(d->cmd, cmd, sizeof cmd, x, y, s);

    pid = fork();
    if (pid < 0) {
        logmsg("fork: %s", strerror(errno));
        return;
    }
    if (pid == 0) {
        int lf, dn;

        (void)setsid();
        lf = open(g_logpath, O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (lf >= 0) {
            (void)dup2(lf, STDOUT_FILENO);
            (void)dup2(lf, STDERR_FILENO);
            if (lf > STDERR_FILENO)
                close(lf);
        }
        dn = open("/dev/null", O_RDONLY);
        if (dn >= 0) {
            (void)dup2(dn, STDIN_FILENO);
            if (dn > STDIN_FILENO)
                close(dn);
        }
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
    /* SIGCHLD is SIG_IGN: the child is reaped automatically. */
}

static void do_trigger(struct dev *d, int s, const char *why)
{
    int64_t t = now_ms();
    int32_t x = slot_x(d, s);
    int32_t y = slot_y(d, s);

    if (t - d->last_cmd_ms < d->debounce_ms) {
        logmsg("tap ignored (debounce %dms) slot=%d x=%d y=%d", d->debounce_ms,
               s, x, y);
        if (d->dump)
            printf("  [trigger] slot=%d x=%d y=%d suppressed by debounce\n",
                   s, x, y);
        return;
    }
    d->last_cmd_ms = t;

    logmsg("TAP (%s) slot=%d x=%d y=%d", why, s, x, y);
    if (d->dump)
        printf("  [trigger] (%s) slot=%d x=%d y=%d\n", why, s, x, y);

    if (!d->cmd) {
        logmsg("no --bottom-cmd configured");
        return;
    }
    logmsg("exec: %s", d->cmd);
    spawn_cmd(d, s, x, y);
}

/* ------------------------------------------------------------------ */
/* recovery helpers                                                   */
/* ------------------------------------------------------------------ */

static void reset_all(struct dev *d, int announce_release)
{
    int s;

    if (announce_release && d->grab && d->uifd >= 0) {
        for (s = 0; s < d->nslots; s++) {
            if (!d->slots[s].emitted)
                continue;
            if (d->have_slot_axis)
                (void)u_write_raw(d, EV_ABS, ABS_MT_SLOT, s);
            if (d->ix_id >= 0)
                (void)u_write_raw(d, EV_ABS, ABS_MT_TRACKING_ID, -1);
            d->slots[s].emitted = 0;
        }
        if (d->has_btn_touch && d->out_touch)
            (void)u_write_raw(d, EV_KEY, BTN_TOUCH, 0);
        (void)u_write_raw(d, EV_SYN, SYN_REPORT, 0);
        d->out_touch = 0;
        d->out_finger = d->out_double = d->out_triple = 0;
        d->out_slot = -1;
        d->any_emit = 0;
    }

    for (s = 0; s < d->nslots; s++) {
        struct slot *sl = &d->slots[s];
        memset(sl, 0, sizeof *sl);
        if (d->ix_id >= 0)
            sl->val[d->ix_id] = -1;
    }
    d->cur_slot = 0;
}

static void drain(struct dev *d)
{
    struct input_event ev;
    (void)reset_all(d, 0);
    while (read(d->fd, &ev, sizeof ev) == (ssize_t)sizeof ev)
        ;
}

/*
 * Refuse to grab while a contact may be in progress.  Grabbing in the middle
 * of a touch can leave the old UI with a phantom pressed finger after exit,
 * because it never sees the matching release.
 */
static int wait_quiet(struct dev *d, int quiet_ms, int max_ms)
{
    int64_t start = now_ms();
    int64_t last = start;
    struct input_event ev;

    while (now_ms() - start < max_ms) {
        ssize_t n;

        if (g_stop)
            return -1;
        n = read(d->fd, &ev, sizeof ev);

        if (n == (ssize_t)sizeof ev) {
            last = now_ms();
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) {
            if (now_ms() - last >= quiet_ms)
                return 0;
            usleep(5000);
            continue;
        }
        if (n == 0) {
            if (now_ms() - last >= quiet_ms)
                return 0;
            usleep(5000);
            continue;
        }
        return -1;
    }
    return -1;
}

/* ------------------------------------------------------------------ */
/* main                                                               */
/* ------------------------------------------------------------------ */

static void usage(const char *argv0)
{
    fprintf(stderr,
        "usage: %s [options]\n"
        "\n"
        "  --dump                print every event and the slot state (stdout)\n"
        "  --grab                EVIOCGRAB event1 + uinput pass-through\n"
        "  --bottom-cmd CMD      shell command for a bottom-bar tap; %%x, %%y,\n"
        "                        %%slot are substituted\n"
        "  --bottom-y N          bar top in screen coords (default 710)\n"
        "  --screen-h N          screen height in screen coords (default 800)\n"
        "  --bottom-y-raw N      bar top directly in device abs units\n"
        "  --trigger down|up     fire on contact down (default) or release\n"
        "  --debounce-ms N       minimum gap between commands (default 400)\n"
        "  --dev PATH            input device (default %s)\n"
        "  --log PATH            log file (default %s)\n"
        "  --daemon              fork into the background\n"
        "  --help                this text\n"
        "\n"
        "Recovery: EVIOCGRAB is dropped by the kernel when this process exits,\n"
        "including SIGKILL.  'killall k7touchd' is always safe.\n",
        argv0, DEFAULT_DEV, DEFAULT_LOG);
}

static int parse_args(int argc, char **argv, struct dev *d, int *daemonize)
{
    int i;

    d->fd = -1;
    d->uifd = -1;
    d->want_grab = 0;
    d->dump = 0;
    d->cmd = NULL;
    d->dev_path = DEFAULT_DEV;
    d->trigger_up = 0;
    d->bottom_y_screen = 710;
    d->screen_h = 800;
    d->raw_bottom_y = -1;
    d->debounce_ms = 400;
    *daemonize = 0;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        int need = (i + 1 < argc);

        if (!strcmp(a, "--dump")) {
            d->dump = 1;
        } else if (!strcmp(a, "--grab")) {
            d->want_grab = 1;
        } else if (!strcmp(a, "--daemon")) {
            *daemonize = 1;
        } else if (!strcmp(a, "--help") || !strcmp(a, "-h")) {
            usage(argv[0]);
            exit(0);
        } else if (!strcmp(a, "--bottom-cmd") && need) {
            d->cmd = argv[++i];
        } else if (!strcmp(a, "--bottom-y") && need) {
            d->bottom_y_screen = atoi(argv[++i]);
        } else if (!strcmp(a, "--screen-h") && need) {
            d->screen_h = atoi(argv[++i]);
        } else if (!strcmp(a, "--bottom-y-raw") && need) {
            d->raw_bottom_y = atoi(argv[++i]);
        } else if (!strcmp(a, "--trigger") && need) {
            const char *v = argv[++i];
            if (!strcmp(v, "up"))
                d->trigger_up = 1;
            else if (!strcmp(v, "down"))
                d->trigger_up = 0;
            else {
                fprintf(stderr, "bad --trigger '%s'\n", v);
                return -1;
            }
        } else if (!strcmp(a, "--debounce-ms") && need) {
            d->debounce_ms = atoi(argv[++i]);
        } else if (!strcmp(a, "--dev") && need) {
            d->dev_path = argv[++i];
        } else if (!strcmp(a, "--log") && need) {
            g_logpath = argv[++i];
        } else {
            fprintf(stderr, "unknown or incomplete option: %s\n", a);
            usage(argv[0]);
            return -1;
        }
    }
    if (d->screen_h < 2) {
        fprintf(stderr, "--screen-h too small\n");
        return -1;
    }
    if (d->debounce_ms < 0)
        d->debounce_ms = 0;
    if (d->dump && *daemonize) {
        fprintf(stderr, "--dump and --daemon are incompatible\n");
        return -1;
    }
    return 0;
}

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

/*
 * A daemon must not resolve a relative --log path against "/", so pin it to
 * the directory it was started from.
 */
static char g_logbuf[512];

static void absolutize_log_path(void)
{
    size_t n;

    if (g_logpath[0] == '/')
        return;
    if (!getcwd(g_logbuf, sizeof g_logbuf))
        return;
    n = strlen(g_logbuf);
    if (n + 1 + strlen(g_logpath) + 1 > sizeof g_logbuf)
        return;
    g_logbuf[n] = '/';
    memcpy(g_logbuf + n + 1, g_logpath, strlen(g_logpath) + 1);
    g_logpath = g_logbuf;
}

int main(int argc, char **argv)
{
    struct dev d;
    struct sigaction sa;
    const char *devpath = DEFAULT_DEV;
    int daemonize = 0;
    int oflags;
    int64_t t0;

    memset(&d, 0, sizeof d);
    if (parse_args(argc, argv, &d, &daemonize) < 0)
        return 2;
    devpath = d.dev_path;
    absolutize_log_path();

    g_logfd = open(g_logpath, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (g_logfd < 0) {
        ensure_parent_dir(g_logpath);
        g_logfd = open(g_logpath, O_WRONLY | O_CREAT | O_APPEND, 0644);
    }
    if (g_logfd < 0) {
        fprintf(stderr, "cannot open log %s: %s\n", g_logpath, strerror(errno));
        g_logfd = STDERR_FILENO;
    }

    if (daemonize) {
        pid_t p;

        if (g_logfd == STDERR_FILENO) {
            fprintf(stderr, "--daemon needs a writable --log file\n");
            return 1;
        }
        p = fork();
        if (p < 0) {
            perror("fork");
            return 1;
        }
        if (p > 0)
            _exit(0);
        if (setsid() < 0)
            _exit(1);
        p = fork();
        if (p < 0)
            _exit(1);
        if (p > 0)
            _exit(0);
        (void)!chdir("/");
        {
            int dn = open("/dev/null", O_RDWR);
            if (dn >= 0) {
                (void)dup2(dn, STDIN_FILENO);
                (void)dup2(dn, STDOUT_FILENO);
                (void)dup2(dn, STDERR_FILENO);
                if (dn > STDERR_FILENO)
                    close(dn);
            }
        }
    }

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0; /* no SA_RESTART: we want EINTR on read() */
    (void)sigaction(SIGINT, &sa, NULL);
    (void)sigaction(SIGTERM, &sa, NULL);
    (void)sigaction(SIGHUP, &sa, NULL);
    (void)signal(SIGPIPE, SIG_IGN);
    (void)signal(SIGCHLD, SIG_IGN);

    if (d.dump)
        setvbuf(stdout, NULL, _IOLBF, 0);

    d.fd = open(devpath, O_RDONLY | O_NONBLOCK);
    if (d.fd < 0) {
        logmsg("open %s: %s", devpath, strerror(errno));
        return 1;
    }

    t0 = now_ms();
    logmsg("=== k7touchd start (pid=%ld) ===", (long)getpid());
    logmsg("mode=%s%s, dev=%s, cmd=%s", d.want_grab ? "grab" : "listen",
           d.trigger_up ? " (trigger=up)" : "", devpath,
           d.cmd ? d.cmd : "(none)");

    if (read_caps(&d) < 0) {
        logmsg("EVIOCGBIT: %s", strerror(errno));
        close(d.fd);
        return 1;
    }
    build_abs_model(&d);
    d.thr = compute_threshold(&d);
    log_caps(&d);

    if (d.want_grab && !d.mtb) {
        logmsg("--grab requested but this device is not MT-B; falling back to listen mode");
        d.want_grab = 0;
    }
    if (d.want_grab && !d.cmd)
        logmsg("WARNING: --grab without --bottom-cmd will swallow bottom taps");

    if (d.want_grab) {
        int one = 1;
        if (wait_quiet(&d, 250, 2000) < 0) {
            logmsg("touch is active (or unreadable); refusing to grab, "
                   "staying in listen mode");
            d.want_grab = 0;
        } else if (ioctl(d.fd, EVIOCGRAB, &one) < 0) {
            logmsg("EVIOCGRAB: %s; falling back to listen mode", strerror(errno));
            d.want_grab = 0;
        } else {
            d.grab = 1;
            logmsg("EVIOCGRAB acquired (exclusive)");
        }
    }

    drain(&d); /* throw away stale queued events */

    if (d.grab) {
        if (uinput_create(&d) < 0) {
            logmsg("uinput unavailable; falling back to listen mode");
            teardown_uinput(&d, 1);
        } else {
            logmsg("uinput device '%s' created", VIRT_NAME);
            log_uinput_node();
        }
    }

    /* blocking reads from here on */
    oflags = fcntl(d.fd, F_GETFL, 0);
    if (oflags >= 0)
        (void)fcntl(d.fd, F_SETFL, oflags & ~O_NONBLOCK);

    while (!g_stop) {
        struct input_event ev;
        ssize_t n = read(d.fd, &ev, sizeof ev);

        if (n == (ssize_t)sizeof ev) {
            if (ev.type == EV_SYN && ev.code == SYN_DROPPED) {
                logmsg("SYN_DROPPED: resetting state and releasing all contacts");
                reset_all(&d, 1);
                continue;
            }
            if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
                process_frame(&d);
                continue;
            }
            feed(&d, &ev);
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && errno == EAGAIN) {
            usleep(1000);
            continue;
        }
        logmsg("read: %s", n < 0 ? strerror(errno) : "short read");
        break;
    }

    logmsg("stopping (uptime %lld ms)", (long long)(now_ms() - t0));
    teardown_uinput(&d, 1);
    if (d.grab) {
        (void)ioctl(d.fd, EVIOCGRAB, 0);
        d.grab = 0;
        logmsg("EVIOCGRAB released");
    }
    close(d.fd);
    if (g_logfd > STDERR_FILENO)
        close(g_logfd);
    return 0;
}
