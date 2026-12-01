#include <X11/Xlib.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
int main(int argc, char **argv) {
    write(2, "START\n", 6);
    if (argc < 6) { write(2, "USAGE\n", 6); return 2; }
    Display *d = XOpenDisplay(NULL);
    write(2, "OPENED\n", 7);
    if (!d) return 1;
    Window w = (Window)strtoul(argv[1], NULL, 0);
    XMoveResizeWindow(d, w, atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), atoi(argv[5]));
    XMapRaised(d, w);
    XSetInputFocus(d, w, RevertToPointerRoot, CurrentTime);
    XFlush(d);
    write(2, "DONE\n", 5);
    XCloseDisplay(d);
    return 0;
}
