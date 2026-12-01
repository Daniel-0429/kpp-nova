// kppchevron v2 — status-bar chevron overlay for the KPP (V2) control center.
// v2 changes: bigger/wider, pure black, XShape mask (no white box -> no ragged
// edges), auto-hide while the control-center panel is open, auto-return.
//
// Build: zig cc -target arm-linux-gnueabi.2.20 -O2 -Iinclude -o kppchevron \
//          kppchevron.c -Lxlib -lX11 -lXext
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/shape.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/select.h>

#define CW 72
#define CH 18
#define STROKE 4

static int count_kpp_windows(Display *d, Window root) {
    Window r, p, *kids = NULL;
    unsigned n = 0;
    int cnt = 0;
    if (!XQueryTree(d, root, &r, &p, &kids, &n)) return -1;
    for (unsigned i = 0; i < n; i++) {
        char *name = NULL;
        if (XFetchName(d, kids[i], &name) && name) {
            if (strstr(name, "KPPMainApp") || strstr(name, "kpp")) cnt++;
            XFree(name);
        }
    }
    if (kids) XFree(kids);
    return cnt;
}

static void build_shape(Display *d, Window w) {
    /* 1-bit mask: only the chevron strokes are opaque */
    Pixmap mask = XCreatePixmap(d, w, CW, CH, 1);
    GC mg = XCreateGC(d, mask, 0, NULL);
    XSetForeground(d, mg, 0);
    XFillRectangle(d, mask, mg, 0, 0, CW, CH);
    XSetForeground(d, mg, 1);
    XSetLineAttributes(d, mg, STROKE, LineSolid, CapButt, JoinMiter);
    XDrawLine(d, mask, mg, 6, 5, CW / 2, 13);
    XDrawLine(d, mask, mg, CW / 2, 13, CW - 6, 5);
    XShapeCombineMask(d, w, ShapeBounding, 0, 0, mask, ShapeSet);
    /* input area = whole rect, so the user can tap around the glyph */
    XRectangle in = { 0, 0, CW, CH };
    XShapeCombineRectangles(d, w, ShapeInput, 0, 0, &in, 1, ShapeSet, Unsorted);
    XFreeGC(d, mg);
    XFreePixmap(d, mask);
}

static void draw(Display *d, Window w, GC gc) {
    XSetForeground(d, gc, BlackPixel(d, DefaultScreen(d)));
    XClearWindow(d, w);
    XSetLineAttributes(d, gc, STROKE, LineSolid, CapButt, JoinMiter);
    XDrawLine(d, w, gc, 6, 5, CW / 2, 13);
    XDrawLine(d, w, gc, CW / 2, 13, CW - 6, 5);
    XFlush(d);
}

int main(int argc, char **argv) {
    Display *d = XOpenDisplay(NULL);
    if (!d) { write(2, "no display\n", 11); return 1; }
    int scr = DefaultScreen(d);
    Window root = DefaultRootWindow(d);
    int X = (argc > 1) ? atoi(argv[1]) : 268;
    int Y = (argc > 2) ? atoi(argv[2]) : 8;

    XSetWindowAttributes a;
    a.override_redirect = True;
    a.background_pixel  = BlackPixel(d, scr);
    a.event_mask        = ButtonPressMask | ExposureMask;
    Window w = XCreateWindow(d, root, X, Y, CW, CH, 0, CopyFromParent, InputOutput,
                             CopyFromParent,
                             CWOverrideRedirect | CWBackPixel | CWEventMask, &a);
    GC gc = XCreateGC(d, w, 0, NULL);
    build_shape(d, w);
    XMapRaised(d, w);
    draw(d, w, gc);

    int hidden = 0, baseline = count_kpp_windows(d, root), grace = 0;
    (void)baseline;

    for (;;) {
        fd_set fds; struct timeval tv;
        FD_ZERO(&fds); FD_SET(ConnectionNumber(d), &fds);
        tv.tv_sec = 1; tv.tv_usec = 0;
        int r = select(ConnectionNumber(d) + 1, &fds, NULL, NULL, &tv);

        if (r > 0) {
            while (XPending(d)) {
                XEvent e; XNextEvent(d, &e);
                if (e.type == Expose) { draw(d, w, gc); }
                else if (e.type == ButtonPress && !hidden) {
                    baseline = count_kpp_windows(d, root);
                    XUnmapWindow(d, w);          /* arrow disappears */
                    XFlush(d);
                    hidden = 1;
                    grace = 15;   /* stay hidden 15s while panel is open */
                    system("lipc-set-prop com.lab126.kppchromebar "
                           "configurePillState openedByTap >/dev/null 2>&1");
                    FILE *f = fopen("/mnt/us/kpp/chevron.log", "a");
                    if (f) { fprintf(f, "tap baseline=%d\n", baseline); fclose(f); }
                }
            }
            continue;
        }

        if (hidden) {
            if (grace > 0) { grace--; continue; }
            hidden = 0;
            XMapRaised(d, w);
            draw(d, w, gc);
        } else {
            XRaiseWindow(d, w);              /* keep above other windows */
        }
    }
    return 0;
}
