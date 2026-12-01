#include <X11/Xlib.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
int main(int argc, char **argv) {
    if (argc < 4) { write(2, "usage: id x y\n", 14); return 2; }
    Display *d = XOpenDisplay(NULL);
    if (!d) { write(2, "no display\n", 11); return 1; }
    Window w = (Window)strtoul(argv[1], NULL, 0);
    int x = atoi(argv[2]), y = atoi(argv[3]);
    XEvent e;
    memset(&e, 0, sizeof(e));
    e.xbutton.display = d; e.xbutton.window = w; e.xbutton.root = DefaultRootWindow(d);
    e.xbutton.x = x; e.xbutton.y = y; e.xbutton.x_root = x; e.xbutton.y_root = y;
    e.xbutton.same_screen = True; e.xbutton.button = 1; e.xbutton.state = 0;
    e.xbutton.type = ButtonPress;
    XSendEvent(d, w, True, ButtonPressMask, &e);
    e.xbutton.type = ButtonRelease;
    XSendEvent(d, w, True, ButtonReleaseMask, &e);
    XFlush(d);
    write(2, "OK\n", 3);
    XCloseDisplay(d);
    return 0;
}
