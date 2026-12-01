/* xhotspots — invisible tap zones that re-dispatch synthetic taps.
 *
 * The 5.16 KPP reader toolbar buttons marked notifyLegacyApp=true cannot drive
 * the 5.12 Java reader (no com.lab126.reader.KPPBridge lipc source here).  But
 * every function IS reachable by tapping the Java reader's own toolbar at fixed
 * coordinates (verified: Aa menu, GoTo dialog, bookmark toggle).  So each KPP
 * button position gets an InputOnly hotspot that replays those taps via xtap.
 *
 * Hotspots (600x800 portrait):
 *   back     x 0..119   y 56..125  -> appmgrd close 1   (leave the book)
 *   aa       x 240..400 y 56..125  -> Java Aa (60,155) then Font&Page (135,232)
 *   goto     x 400..480 y 56..125  -> Java GO TO (458,155)
 *   bookmark x 480..500 y 56..125  -> Java bookmark (529,155)
 *
 * usage: xhotspots
 */
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void tap(Display *d, int x, int y) {
    char cmd[128];
    snprintf(cmd, sizeof(cmd),
             "LD_PRELOAD= DISPLAY=:0 /mnt/us/kpp/xtap %d %d >/dev/null 2>&1",
             x, y);
    system(cmd);
}

static void leave_book(void) {
    system("LD_PRELOAD= lipc-set-prop com.lab126.appmgrd close 1 >/dev/null 2>&1");
}

int main(void) {
    Display *d = XOpenDisplay(NULL);
    if (!d) return 3;
    Window root = DefaultRootWindow(d);
    XSetWindowAttributes a;
    a.override_redirect = True;
    a.event_mask = ButtonPressMask;

    struct { const char *name; int x, y, w, h; } zones[] = {
        { "back",     0,   56, 120, 70 },
        { "aa",       240, 56, 160, 70 },
        { "goto",     400, 56, 80,  70 },
        { "bookmark", 480, 56, 50,  70 },
    };
    Window wins[4];
    for (int i = 0; i < 4; i++) {
        wins[i] = XCreateWindow(d, root, zones[i].x, zones[i].y, zones[i].w,
                                zones[i].h, 0, 0, InputOnly, CopyFromParent,
                                CWOverrideRedirect | CWEventMask, &a);
        XMapRaised(d, wins[i]);
    }
    XFlush(d);

    for (;;) {
        XEvent e;
        XNextEvent(d, &e);
        if (e.type != ButtonPress) continue;
        int which = -1;
        for (int i = 0; i < 4; i++)
            if (e.xbutton.window == wins[i]) { which = i; break; }
        if (which < 0) continue;
        switch (which) {
        case 0: leave_book(); break;
        case 1: /* Aa: open Java menu, then Font & Page Settings */
            tap(d, 60, 155);
            usleep(600000);
            tap(d, 135, 232);
            break;
        case 2: tap(d, 458, 155); break;  /* GO TO */
        case 3: tap(d, 529, 155); break;  /* bookmark */
        }
    }
}
