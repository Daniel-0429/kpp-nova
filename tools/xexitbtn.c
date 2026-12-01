/* xexitbtn — invisible tap zone over the KPP reader back button.
 *
 * Tapping it runs: lipc-set-prop com.lab126.appmgrd close 1
 * (the working way to leave a book on 5.12 + 5.16 appmgrd; the KPP back
 * buttons cannot drive the 5.12 Java reader).
 *
 * The window is InputOnly on purpose: it must swallow the tap but must NOT
 * paint anything, otherwise it erases the toolbar pixels underneath it (the
 * Kindle framebuffer is shared, so an InputOutput window with no background
 * shows garbage).
 *
 * usage: xexitbtn [x y w h]
 */
#include <X11/Xlib.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv) {
    Display *d = XOpenDisplay(NULL);
    if (!d) return 3;
    int x = argc > 1 ? atoi(argv[1]) : 0;
    int y = argc > 2 ? atoi(argv[2]) : 56;
    int w = argc > 3 ? atoi(argv[3]) : 120;
    int h = argc > 4 ? atoi(argv[4]) : 70;
    Window root = DefaultRootWindow(d);
    XSetWindowAttributes a;
    a.override_redirect = True;
    a.event_mask = ButtonPressMask;
    Window win = XCreateWindow(d, root, x, y, w, h, 0, 0, InputOnly,
                               CopyFromParent,
                               CWOverrideRedirect | CWEventMask, &a);
    XMapRaised(d, win);
    XFlush(d);
    for (;;) {
        XEvent e;
        XNextEvent(d, &e);
        if (e.type == ButtonPress)
            system("LD_PRELOAD= lipc-set-prop com.lab126.appmgrd close 1 >/dev/null 2>&1");
    }
}
