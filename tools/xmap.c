#include <X11/Xlib.h>
#include <stdlib.h>
int main(int argc, char **argv) {
    if (argc < 2) return 2;
    Display *d = XOpenDisplay(NULL);
    if (!d) return 3;
    Window w = (Window)strtoul(argv[1], NULL, 0);
    if (argc >= 6)
        XMoveResizeWindow(d, w, atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), atoi(argv[5]));
    XMapRaised(d, w);
    XFlush(d);
    XCloseDisplay(d);
    return 0;
}
