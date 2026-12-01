#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>
#include <stdlib.h>
#include <unistd.h>
int main(int argc, char **argv) {
    if (argc < 3) { write(2, "usage: x y\n", 11); return 2; }
    Display *d = XOpenDisplay(NULL);
    if (!d) { write(2, "no display\n", 11); return 1; }
    int ev, err, maj, min;
    if (!XTestQueryExtension(d, &ev, &err, &maj, &min)) {
        write(2, "no XTEST\n", 9);
        return 3;
    }
    int x = atoi(argv[1]), y = atoi(argv[2]);
    XTestFakeMotionEvent(d, 0, x, y, CurrentTime);
    XTestFakeButtonEvent(d, 1, True, CurrentTime);
    XTestFakeButtonEvent(d, 1, False, CurrentTime);
    XFlush(d);
    write(2, "OK\n", 3);
    XCloseDisplay(d);
    return 0;
}
