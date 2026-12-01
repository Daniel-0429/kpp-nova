/* xredraw — force a window to repaint (unmap + map).
 * On Kindle the framebuffer is shared, so a full-screen e-ink refresh by the
 * reader erases chrome pixels even though the chrome window is still mapped.
 * Unmapping and remapping generates Expose so the toolkit redraws it. */
#include <X11/Xlib.h>
#include <stdlib.h>
#include <unistd.h>
int main(int argc, char **argv) {
    if (argc < 2) return 2;
    Display *d = XOpenDisplay(NULL);
    if (!d) return 3;
    Window w = (Window)strtoul(argv[1], NULL, 0);
    XUnmapWindow(d, w);
    XSync(d, False);
    usleep(120000);
    XMapRaised(d, w);
    XSync(d, False);
    XCloseDisplay(d);
    return 0;
}
