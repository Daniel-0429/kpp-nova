/*
 * k7touchd_selftest.c - host-side test for the k7touchd frame state machine.
 *
 * Build:  gcc -O1 -Wall -Wextra -o k7touchd_selftest k7touchd_selftest.c
 * Run:    ./k7touchd_selftest
 *
 * It includes k7touchd.c with main() renamed, substitutes the uinput fd with
 * a pipe, feeds synthetic MT-B frames and checks the emitted event stream.
 * No kernel device, no root, no device access.
 */

#define main k7touchd_main
#include "k7touchd.c"
#undef main

static int g_outfd[2];
static struct input_event g_out[512];
static int g_nout;
static int g_fail;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            printf("  FAIL: ");                                                \
            printf(__VA_ARGS__);                                               \
            printf("\n");                                                      \
            g_fail++;                                                          \
        }                                                                      \
    } while (0)

static const char *nm(const struct input_event *e)
{
    if (e->type == EV_ABS)
        return absname(e->code);
    if (e->type == EV_KEY)
        return keyname(e->code);
    return synname(e->code);
}

static void collect(void)
{
    struct input_event e;
    while (g_nout < (int)(sizeof g_out / sizeof g_out[0]) &&
           read(g_outfd[0], &e, sizeof e) == (ssize_t)sizeof e)
        g_out[g_nout++] = e;
}

static void show(const char *tag)
{
    int i;
    printf("%s: %d emitted\n", tag, g_nout);
    for (i = 0; i < g_nout; i++)
        printf("   %-20s %d\n", nm(&g_out[i]), g_out[i].value);
}

static void reset_out(void)
{
    collect();
    g_nout = 0;
}

static void init(struct dev *d, int trigger_up, int debounce_ms)
{
    int s;

    memset(d, 0, sizeof *d);
    d->fd = -1;
    d->uifd = g_outfd[1];
    d->grab = 1;
    d->dump = 0;
    d->cmd = NULL;
    d->trigger_up = trigger_up;
    d->ix_x = 0;
    d->ix_y = 1;
    d->ix_id = 2;
    d->nacodes = 3;
    d->acodes[0] = ABS_MT_POSITION_X;
    d->acodes[1] = ABS_MT_POSITION_Y;
    d->acodes[2] = ABS_MT_TRACKING_ID;
    d->nslots = 2;
    d->have_slot_axis = 1;
    d->mtb = 1;
    d->thr = 710;
    d->screen_h = 800;
    d->bottom_y_screen = 710;
    d->debounce_ms = debounce_ms;
    d->has_btn_touch = 1;
    d->has_btn_finger = 1;
    d->has_btn_double = 1;
    d->has_btn_triple = 1;
    d->out_slot = -1;
    for (s = 0; s < MAX_SLOTS; s++) {
        d->slots[s].val[2] = -1;
        d->slots[s].announced_id = -1;
    }
    reset_out();
}

static void ev(struct dev *d, int type, int code, int value)
{
    struct input_event e;
    memset(&e, 0, sizeof e);
    e.type = (uint16_t)type;
    e.code = (uint16_t)code;
    e.value = value;
    feed(d, &e);
}

static void frame(struct dev *d)
{
    process_frame(d);
    collect();
}

static int count(int type, int code, int value)
{
    int i, n = 0;
    for (i = 0; i < g_nout; i++)
        if (g_out[i].type == type && g_out[i].code == code &&
            g_out[i].value == value)
            n++;
    return n;
}

static int __attribute__((unused)) any(int type, int code)
{
    int i;
    for (i = 0; i < g_nout; i++)
        if (g_out[i].type == type && g_out[i].code == code)
            return 1;
    return 0;
}


int main(void)
{
    struct dev d;
    int trk = 0;

    if (pipe(g_outfd) != 0) {
        perror("pipe");
        return 1;
    }
    fcntl(g_outfd[0], F_SETFL, O_NONBLOCK);
    g_logfd = open("/dev/null", O_WRONLY);

    /* ---- A: plain tap above the bar is forwarded verbatim ---------- */
    init(&d, 0, 0);
    ev(&d, EV_ABS, ABS_MT_SLOT, 0);
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, trk);
    ev(&d, EV_ABS, ABS_MT_POSITION_X, 300);
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 400);
    frame(&d);
    show("A down (y=400)");
    CHECK(d.slots[0].emitted == 1, "slot 0 should be announced");
    CHECK(count(EV_ABS, ABS_MT_TRACKING_ID, trk) == 1, "tracking id %d", trk);
    CHECK(count(EV_ABS, ABS_MT_POSITION_Y, 400) == 1, "y forwarded");
    CHECK(count(EV_KEY, BTN_TOUCH, 1) == 1, "BTN_TOUCH 1");
    CHECK(count(EV_KEY, BTN_TOOL_FINGER, 1) == 1, "single finger");
    CHECK(count(EV_KEY, BTN_TOOL_DOUBLETAP, 1) == 0, "no doubletap");
    CHECK(d.last_cmd_ms == 0, "must not trigger");

    reset_out();
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, -1);
    frame(&d);
    show("A up");
    CHECK(count(EV_ABS, ABS_MT_TRACKING_ID, -1) == 1, "release forwarded");
    CHECK(count(EV_KEY, BTN_TOUCH, 0) == 1, "BTN_TOUCH 0");
    CHECK(count(EV_KEY, BTN_TOOL_FINGER, 0) == 1, "finger released");

    /* ---- B: tap inside the bar is swallowed and triggers ---------- */
    init(&d, 0, 0);
    ev(&d, EV_ABS, ABS_MT_SLOT, 0);
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, 8);
    ev(&d, EV_ABS, ABS_MT_POSITION_X, 300);
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 780);
    frame(&d);
    show("B down (y=780)");
    CHECK(g_nout == 0, "bottom contact must not reach the virtual device");
    CHECK(d.last_cmd_ms != 0, "bottom tap must trigger");

    reset_out();
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, -1);
    frame(&d);
    show("B up");
    CHECK(g_nout == 0, "nothing to release");

    /* ---- C: born in the bar, dragged up, stays suppressed --------- */
    init(&d, 0, 0);
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, 9);
    ev(&d, EV_ABS, ABS_MT_POSITION_X, 200);
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 760);
    frame(&d);
    reset_out();
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 300);
    frame(&d);
    show("C drag up");
    CHECK(g_nout == 0, "a suppressed contact must stay suppressed");
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, -1);
    frame(&d);
    CHECK(g_nout == 0, "still nothing on release");

    /* ---- D: born above, dragged into the bar: keeps working ------- */
    init(&d, 0, 0);
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, 10);
    ev(&d, EV_ABS, ABS_MT_POSITION_X, 300);
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 400);
    frame(&d);
    reset_out();
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 780);
    frame(&d);
    show("D drag down");
    CHECK(count(EV_ABS, ABS_MT_POSITION_Y, 780) == 1, "drag forwarded");
    CHECK(d.last_cmd_ms == 0, "drag into the bar must not trigger");
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, -1);
    frame(&d);

    /* ---- E: two fingers, one in the bar ---------------------------- */
    init(&d, 0, 0);
    ev(&d, EV_ABS, ABS_MT_SLOT, 0);
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, 20);
    ev(&d, EV_ABS, ABS_MT_POSITION_X, 100);
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 750);
    frame(&d);
    CHECK(g_nout == 0, "bottom finger hidden");
    ev(&d, EV_ABS, ABS_MT_SLOT, 1);
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, 21);
    ev(&d, EV_ABS, ABS_MT_POSITION_X, 400);
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 300);
    frame(&d);
    show("E second finger above");
    CHECK(count(EV_ABS, ABS_MT_TRACKING_ID, 21) == 1, "top finger announced");
    CHECK(count(EV_KEY, BTN_TOOL_DOUBLETAP, 1) == 0,
          "only one visible finger -> no doubletap");
    CHECK(count(EV_KEY, BTN_TOOL_FINGER, 1) == 1, "one visible finger");

    reset_out();
    ev(&d, EV_ABS, ABS_MT_SLOT, 1);
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, -1);
    frame(&d);
    show("E top finger up");
    CHECK(count(EV_KEY, BTN_TOUCH, 0) == 1, "no visible finger left");
    CHECK(count(EV_ABS, ABS_MT_TRACKING_ID, -1) == 1, "release emitted");

    /* ---- F: tracking id arrives one frame before the position ----- */
    init(&d, 0, 0);
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, 30);
    frame(&d);
    show("F id only (held)");
    CHECK(g_nout == 0, "must not announce before classification");
    CHECK(d.last_cmd_ms == 0, "no position yet");
    ev(&d, EV_ABS, ABS_MT_POSITION_X, 200);
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 790);
    frame(&d);
    show("F position arrived (bottom)");
    CHECK(g_nout == 0, "must be swallowed");
    CHECK(d.last_cmd_ms != 0, "trigger after classification");

    /* ---- G: new tracking id without -1 (driver quirk) -------------- */
    init(&d, 0, 0);
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, 40);
    ev(&d, EV_ABS, ABS_MT_POSITION_X, 100);
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 100);
    frame(&d);
    reset_out();
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, 41);
    ev(&d, EV_ABS, ABS_MT_POSITION_X, 110);
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 110);
    frame(&d);
    show("G id 40 -> 41");
    CHECK(count(EV_ABS, ABS_MT_TRACKING_ID, -1) == 1, "old id released");
    CHECK(count(EV_ABS, ABS_MT_TRACKING_ID, 41) == 1, "new id announced");
    CHECK(d.slots[0].emitted == 1 && d.slots[0].announced_id == 41,
          "state follows the new contact");

    /* ---- H: SYN_DROPPED releases everything ------------------------ */
    init(&d, 0, 0);
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, 50);
    ev(&d, EV_ABS, ABS_MT_POSITION_X, 100);
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 100);
    frame(&d);
    reset_out();
    reset_all(&d, 1);
    collect();
    show("H SYN_DROPPED");
    CHECK(count(EV_ABS, ABS_MT_TRACKING_ID, -1) == 1, "contact released");
    CHECK(count(EV_KEY, BTN_TOUCH, 0) == 1, "BTN_TOUCH cleared");
    CHECK(d.slots[0].active == 0 && d.slots[0].emitted == 0,
          "local state cleared");

    /* ---- I: debounce ------------------------------------------------ */
    init(&d, 0, 400);
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, 60);
    ev(&d, EV_ABS, ABS_MT_POSITION_X, 100);
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 780);
    frame(&d);
    {
        int64_t first = d.last_cmd_ms;
        CHECK(first != 0, "first tap triggers");
        ev(&d, EV_ABS, ABS_MT_TRACKING_ID, -1);
        frame(&d);
        ev(&d, EV_ABS, ABS_MT_TRACKING_ID, 61);
        ev(&d, EV_ABS, ABS_MT_POSITION_X, 120);
        ev(&d, EV_ABS, ABS_MT_POSITION_Y, 790);
        frame(&d);
        CHECK(d.last_cmd_ms == first, "second tap inside debounce ignored");
    }

    /* ---- J: --trigger up ------------------------------------------- */
    init(&d, 1, 0);
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, 70);
    ev(&d, EV_ABS, ABS_MT_POSITION_X, 300);
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 780);
    frame(&d);
    CHECK(d.last_cmd_ms == 0, "trigger=up waits for release");
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, -1);
    frame(&d);
    CHECK(d.last_cmd_ms != 0, "trigger=up fires on release");

    init(&d, 1, 0);
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, 71);
    ev(&d, EV_ABS, ABS_MT_POSITION_X, 300);
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 780);
    frame(&d);
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 300); /* dragged out of the bar */
    frame(&d);
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, -1);
    frame(&d);
    CHECK(d.last_cmd_ms == 0, "released outside the bar -> no trigger");

    /* ---- L: position sent before the tracking id ------------------- */
    init(&d, 0, 0);
    ev(&d, EV_ABS, ABS_MT_POSITION_X, 300);
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 400);
    frame(&d);
    CHECK(g_nout == 0, "no contact yet");
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, 80);
    frame(&d);
    show("L position before id (above bar)");
    CHECK(d.slots[0].emitted == 1, "contact announced on the id frame");
    CHECK(count(EV_ABS, ABS_MT_POSITION_Y, 400) == 1, "stored position used");
    CHECK(d.last_cmd_ms == 0, "no trigger above the bar");

    init(&d, 0, 0);
    ev(&d, EV_ABS, ABS_MT_POSITION_X, 300);
    ev(&d, EV_ABS, ABS_MT_POSITION_Y, 780);
    frame(&d);
    ev(&d, EV_ABS, ABS_MT_TRACKING_ID, 81);
    frame(&d);
    show("L position before id (bottom)");
    CHECK(g_nout == 0, "bottom contact swallowed");
    CHECK(d.last_cmd_ms != 0, "bottom contact triggers");

    /* ---- K: threshold from absinfo (0..4095 device) ---------------- */
    init(&d, 0, 0);
    d.ainfo[1].minimum = 0;
    d.ainfo[1].maximum = 4095;
    d.raw_bottom_y = -1;
    CHECK(compute_threshold(&d) == 3635, "4095-range threshold, got %d",
          compute_threshold(&d));

    /* ---- M: command placeholder substitution ----------------------- */
    {
        char buf[128];
        substitute("a %x b %y c %slot %%", buf, sizeof buf, 12, 34, 2);
        CHECK(strcmp(buf, "a 12 b 34 c 2 %%") == 0, "substitute: '%s'", buf);
    }

    printf("\n%s (%d failures)\n", g_fail ? "FAILED" : "OK", g_fail);
    return g_fail ? 1 : 0;
}
