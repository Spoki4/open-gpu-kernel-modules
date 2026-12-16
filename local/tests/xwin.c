// xwin: one X11 window for the window-hint tests, held until SIGTERM.
//   xwin --fullscreen      a managed window that asks the window manager for
//                          fullscreen (_NET_WM_STATE_FULLSCREEN), as Wine does
//                          for a game
//   xwin --override        an override-redirect (unmanaged) window over the
//                          whole screen, as an X11 game or an overlay maps one
//   xwin --normal          a managed 800x600 window
//   then --role ROLE: WM_WINDOW_ROLE, which Chromium and Electron set
//   ("browser-window"), games not
// Prints "XWIN mapped id=0x... pid=..." once mapped.
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static volatile sig_atomic_t stop;
static void on_signal(int sig) { (void)sig; stop = 1; }

int main(int argc, char **argv)
{
    const char *mode = (argc > 1) ? argv[1] : "--normal";
    const char *role = ((argc > 3) && !strcmp(argv[2], "--role")) ? argv[3] : NULL;
    Display *d = XOpenDisplay(NULL);
    XSetWindowAttributes a;
    unsigned long mask = CWBackPixel;
    int scr, w = 800, h = 600;
    Window win;
    long pid = getpid();
    XEvent ev;

    if (d == NULL)
    {
        printf("FATAL no display\n");
        return 1;
    }
    scr = DefaultScreen(d);
    memset(&a, 0, sizeof(a));
    a.background_pixel = BlackPixel(d, scr);
    if (!strcmp(mode, "--override") || !strcmp(mode, "--fullscreen"))
    {
        w = DisplayWidth(d, scr);
        h = DisplayHeight(d, scr);
    }
    if (!strcmp(mode, "--override"))
    {
        a.override_redirect = True;
        mask |= CWOverrideRedirect;
    }
    win = XCreateWindow(d, RootWindow(d, scr), 0, 0, w, h, 0, CopyFromParent, InputOutput, CopyFromParent, mask, &a);
    XStoreName(d, win, mode + 2);
    XChangeProperty(d, win, XInternAtom(d, "_NET_WM_PID", False), XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&pid, 1);
    if (!strcmp(mode, "--fullscreen"))
    {
        Atom fs = XInternAtom(d, "_NET_WM_STATE_FULLSCREEN", False);
        XChangeProperty(d, win, XInternAtom(d, "_NET_WM_STATE", False), XA_ATOM, 32, PropModeReplace,
                        (unsigned char *)&fs, 1);
    }
    if (role != NULL)
        XChangeProperty(d, win, XInternAtom(d, "WM_WINDOW_ROLE", False), XA_STRING, 8, PropModeReplace,
                        (const unsigned char *)role, (int)strlen(role));
    XSelectInput(d, win, StructureNotifyMask);
    XMapRaised(d, win);
    do
        XNextEvent(d, &ev);
    while (ev.type != MapNotify);
    printf("XWIN mapped id=0x%lx pid=%ld mode=%s\n", (unsigned long)win, pid, mode + 2);
    fflush(stdout);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    while (!stop)
    {
        while (XPending(d))
            XNextEvent(d, &ev);
        usleep(50000);
    }
    XCloseDisplay(d);
    return 0;
}
