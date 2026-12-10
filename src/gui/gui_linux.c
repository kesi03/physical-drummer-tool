/*
 * gui_linux.c - Linux editor backend: an X11 child window fed by its
 * own event thread (poll with a 33 ms timeout so the editor tick runs),
 * blitting the shared framebuffer through XImage.
 */

#include <poll.h>
#include <pthread.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include "pd_gui_internal.h"

typedef struct PdGuiLinux
{
    PdGuiCommon common;
    Display *dpy;
    Window win;
    GC gc;
    Visual *visual;
    int depth;
    Colormap cmap;
    pthread_t thread;
    volatile int stop;
    int thread_started;
    int has_window;
    pthread_mutex_t lock;
} PdGuiLinux;

static void pd_linux_blit(PdGuiLinux *gui)
{
    XImage *img;
    unsigned char *data;
    int w, h, i;
    int rshift = 0, gshift = 0, bshift = 0, rbits = 0, gbits = 0, bbits = 0;
    unsigned long rm, gm, bm;

    if (!gui->dpy || !gui->has_window || !gui->common.fb) return;
    w = gui->common.fb_w;
    h = gui->common.fb_h;
    if (w <= 0 || h <= 0) return;

    rm = gui->visual->red_mask;
    gm = gui->visual->green_mask;
    bm = gui->visual->blue_mask;
    while (rshift < 31 && !((rm >> rshift) & 1UL)) rshift++;
    while (gshift < 31 && !((gm >> gshift) & 1UL)) gshift++;
    while (bshift < 31 && !((bm >> bshift) & 1UL)) bshift++;
    while (rshift + rbits < 31 && ((rm >> (rshift + rbits)) & 1UL)) rbits++;
    while (gshift + gbits < 31 && ((gm >> (gshift + gbits)) & 1UL)) gbits++;
    while (bshift + bbits < 31 && ((bm >> (bshift + bbits)) & 1UL)) bbits++;
    if (rbits == 0) rbits = 8;
    if (gbits == 0) gbits = 8;
    if (bbits == 0) bbits = 8;

    data = (unsigned char *)malloc((size_t)w * (size_t)h * 4);
    if (!data) return;
    for (i = 0; i < w * h; i++)
    {
        uint32_t px = gui->common.fb[i];
        unsigned long r = (px >> 16) & 255, g = (px >> 8) & 255, b = px & 255;
        unsigned long v = ((r >> (8 - rbits)) << rshift) |
                          ((g >> (8 - gbits)) << gshift) |
                          ((b >> (8 - bbits)) << bshift);
        memcpy(data + (size_t)i * 4, &v, 4);
    }
    img = XCreateImage(gui->dpy, gui->visual, (unsigned int)gui->depth, ZPixmap, 0,
                       (char *)data, (unsigned int)w, (unsigned int)h, 32, 0);
    if (img)
    {
        XPutImage(gui->dpy, gui->win, gui->gc, img, 0, 0, 0, 0, (unsigned int)w, (unsigned int)h);
        XDestroyImage(img);   /* frees data too */
    }
    else
    {
        free(data);
    }
}

static int pd_linux_keycode(KeySym ks, int *is_char)
{
    *is_char = 0;
    switch (ks)
    {
    case XK_BackSpace: return 8;
    case XK_Tab: return 9;
    case XK_Return:
    case XK_KP_Enter: return 13;
    case XK_Escape: return 27;
    case XK_Home: return PD_KEY_HOME;
    case XK_End: return PD_KEY_END;
    case XK_Left: return PD_KEY_LEFT;
    case XK_Right: return PD_KEY_RIGHT;
    case XK_Up: return PD_KEY_UP;
    case XK_Down: return PD_KEY_DOWN;
    case XK_Prior: return PD_KEY_PAGEUP;
    case XK_Next: return PD_KEY_PAGEDOWN;
    case XK_Delete: return PD_KEY_DELETE;
    default:
        if (ks >= 32 && ks < 127) { *is_char = 1; return (int)ks; }
        return -1;
    }
}

static void *pd_linux_events(void *arg)
{
    PdGuiLinux *gui = (PdGuiLinux *)arg;
    int fd = ConnectionNumber(gui->dpy);
    while (!gui->stop)
    {
        struct pollfd pfd;
        int pr;
        pfd.fd = fd;
        pfd.events = POLLIN;
        pr = poll(&pfd, 1, 33);
        pthread_mutex_lock(&gui->lock);
        if (pd_editor_tick(gui->common.ed) && gui->has_window)
        {
            pd_gui_draw_now(&gui->common);
            pd_linux_blit(gui);
        }
        if (pr > 0)
        {
            while (XPending(gui->dpy) > 0)
            {
                XEvent ev;
                XNextEvent(gui->dpy, &ev);
                switch (ev.type)
                {
                case Expose:
                    if (ev.xexpose.count == 0 && gui->has_window)
                    {
                        pd_gui_draw_now(&gui->common);
                        pd_linux_blit(gui);
                    }
                    break;
                case ConfigureNotify:
                    if (ev.xconfigure.width > 0 && ev.xconfigure.height > 0)
                    {
                        int lw = (int)(ev.xconfigure.width / gui->common.scale);
                        int lh = (int)(ev.xconfigure.height / gui->common.scale);
                        if (lw != gui->common.logical_w || lh != gui->common.logical_h)
                        {
                            pd_gui_fb_resize(&gui->common, lw, lh);
                            pd_gui_draw_now(&gui->common);
                            pd_linux_blit(gui);
                        }
                    }
                    break;
                case ButtonPress:
                    if (ev.xbutton.button == 1)
                    {
                        pd_editor_mouse(gui->common.ed, ev.xbutton.x, ev.xbutton.y, 1, 1);
                    }
                    else if (ev.xbutton.button == 4)
                    {
                        pd_editor_scroll(gui->common.ed, ev.xbutton.x, ev.xbutton.y, 1);
                    }
                    else if (ev.xbutton.button == 5)
                    {
                        pd_editor_scroll(gui->common.ed, ev.xbutton.x, ev.xbutton.y, -1);
                    }
                    pd_gui_draw_now(&gui->common);
                    if (gui->has_window) pd_linux_blit(gui);
                    break;
                case ButtonRelease:
                    if (ev.xbutton.button == 1)
                    {
                        pd_editor_mouse(gui->common.ed, ev.xbutton.x, ev.xbutton.y, 1, 0);
                        pd_gui_draw_now(&gui->common);
                        if (gui->has_window) pd_linux_blit(gui);
                    }
                    break;
                case MotionNotify:
                    pd_editor_motion(gui->common.ed, ev.xmotion.x, ev.xmotion.y);
                    break;
                case KeyPress:
                case KeyRelease:
                {
                    char buf[32];
                    KeySym ks;
                    int is_char = 0, code;
                    int n = XLookupString(&ev.xkey, buf, (int)sizeof buf - 1, &ks, NULL);
                    code = pd_linux_keycode(ks, &is_char);
                    if (code >= 0)
                    {
                        int down = ev.type == KeyPress;
                        pd_gui_keylog("X11 %s keysym=%lu code=%d textfocus=%d",
                                      down ? "KeyPress" : "KeyRelease", (unsigned long)ks, code,
                                      pd_editor_has_text_focus(gui->common.ed));
                        /* while editing, characters come from XLookupString
                           below; raw keysyms must not reach pad playing */
                        if (!(down && is_char && pd_editor_has_text_focus(gui->common.ed)))
                            pd_editor_key(gui->common.ed, code, down);
                        if (down && is_char && n > 0 && buf[0] >= 32 && buf[0] < 127)
                        {
                            if (pd_gui_is_dup_char(&gui->common, (unsigned char)buf[0]))
                                pd_gui_keylog("X11 char %d dup-suppressed (already via VST3)", (unsigned char)buf[0]);
                            else
                                pd_editor_char(gui->common.ed, (unsigned char)buf[0]);
                        }
                        pd_gui_draw_now(&gui->common);
                        if (gui->has_window) pd_linux_blit(gui);
                    }
                    break;
                }
                default:
                    break;
                }
            }
        }
        pthread_mutex_unlock(&gui->lock);
    }
    return NULL;
}

bool cplug_guiFocus(void *userGUI, bool focused)
{
    PdGuiLinux *gui = (PdGuiLinux *)userGUI;
    pd_gui_keylog("cplug_guiFocus(%d)", focused ? 1 : 0);
    if (focused && gui && gui->dpy && gui->has_window)
        XSetInputFocus(gui->dpy, gui->win, RevertToParent, CurrentTime);
    return true;
}

/* VST3 host-routed keys: mapping lives in pd_editor_map_vst3_key(). */
bool cplug_guiKey(void *userGUI, uint16_t key_char, int32_t key_code, int32_t modifiers, bool down)
{
    PdGuiLinux *gui = (PdGuiLinux *)userGUI;
    int is_char = 0;
    int code;
    (void)modifiers;
    if (!gui || !gui->common.ed) return false;
    code = pd_editor_map_vst3_key((int)key_char, (int)key_code, &is_char);
    pd_gui_keylog("VST3 onKey%s char=%d code=%d -> editor=%d is_char=%d textfocus=%d",
                  down ? "Down" : "Up", (int)key_char, (int)key_code, code, is_char,
                  pd_editor_has_text_focus(gui->common.ed));
    if (code < 0) return false;
    pthread_mutex_lock(&gui->lock);
    pd_editor_key(gui->common.ed, code, down);
    if (down && is_char)
    {
        pd_gui_note_vst3_char(&gui->common, code);
        pd_editor_char(gui->common.ed, code);
    }
    pthread_mutex_unlock(&gui->lock);
    return true;
}

static void pd_linux_grab_keyboard(void *gui_, int grab)
{
    PdGuiLinux *gui = (PdGuiLinux *)gui_;
    if (!gui || !gui->dpy || !gui->has_window) return;
    pd_gui_keylog("grab_keyboard(%d)", grab);
    if (grab) XSetInputFocus(gui->dpy, gui->win, RevertToParent, CurrentTime);
}

void *cplug_createGUI(void *userPlugin)
{
    PdGuiLinux *gui = (PdGuiLinux *)calloc(1, sizeof *gui);
    if (!gui) return NULL;
    pthread_mutex_init(&gui->lock, NULL);
    pd_gui_common_init(&gui->common, (PdPlugin *)userPlugin);
    pd_plugin_set_gui((PdPlugin *)userPlugin, gui, pd_linux_grab_keyboard);
    if (!gui->common.ed) { pthread_mutex_destroy(&gui->lock); free(gui); return NULL; }
    XInitThreads();
    gui->dpy = XOpenDisplay(NULL);
    if (gui->dpy)
    {
        if (pthread_create(&gui->thread, NULL, pd_linux_events, gui) == 0)
            gui->thread_started = 1;
    }
    return gui;
}

void cplug_destroyGUI(void *userGUI)
{
    PdGuiLinux *gui = (PdGuiLinux *)userGUI;
    if (!gui) return;
    gui->stop = 1;
    if (gui->thread_started) pthread_join(gui->thread, NULL);
    pthread_mutex_lock(&gui->lock);
    if (gui->gc && gui->dpy) XFreeGC(gui->dpy, gui->gc);
    if (gui->has_window && gui->dpy) XDestroyWindow(gui->dpy, gui->win);
    pthread_mutex_unlock(&gui->lock);
    if (gui->dpy) XCloseDisplay(gui->dpy);
    pd_gui_common_destroy(&gui->common);
    pthread_mutex_destroy(&gui->lock);
    free(gui);
}

void cplug_setParent(void *userGUI, void *hwnd_or_nsview)
{
    PdGuiLinux *gui = (PdGuiLinux *)userGUI;
    XWindowAttributes attrs;
    XSetWindowAttributes swa;
    if (!gui || !gui->dpy) return;
    pthread_mutex_lock(&gui->lock);
    if (gui->has_window)
    {
        XUnmapWindow(gui->dpy, gui->win);
        XDestroyWindow(gui->dpy, gui->win);
        gui->has_window = 0;
    }
    if (hwnd_or_nsview)
    {
        Window parent = (Window)(uintptr_t)hwnd_or_nsview;
        if (!XGetWindowAttributes(gui->dpy, parent, &attrs))
        {
            pthread_mutex_unlock(&gui->lock);
            return;
        }
        gui->visual = attrs.visual;
        gui->depth = attrs.depth;
        gui->cmap = attrs.colormap;
        memset(&swa, 0, sizeof swa);
        swa.event_mask = ButtonPressMask | ButtonReleaseMask | PointerMotionMask |
                         ButtonMotionMask | KeyPressMask | KeyReleaseMask |
                         ExposureMask | StructureNotifyMask | FocusChangeMask;
        swa.colormap = gui->cmap;
        gui->win = XCreateWindow(gui->dpy, parent, 0, 0,
                                 (unsigned int)gui->common.fb_w, (unsigned int)gui->common.fb_h,
                                 0, gui->depth, InputOutput, gui->visual,
                                 CWEventMask | CWColormap, &swa);
        gui->gc = XCreateGC(gui->dpy, gui->win, 0, NULL);
        gui->has_window = 1;
        XSelectInput(gui->dpy, gui->win, swa.event_mask);
        if (gui->common.visible) XMapWindow(gui->dpy, gui->win);
        XSync(gui->dpy, False);
        pd_gui_draw_now(&gui->common);
        pd_linux_blit(gui);
    }
    pthread_mutex_unlock(&gui->lock);
}

void cplug_setVisible(void *userGUI, bool visible)
{
    PdGuiLinux *gui = (PdGuiLinux *)userGUI;
    if (!gui) return;
    gui->common.visible = visible;
    if (!gui->dpy || !gui->has_window) return;
    pthread_mutex_lock(&gui->lock);
    if (visible)
    {
        XMapWindow(gui->dpy, gui->win);
        pd_gui_draw_now(&gui->common);
        pd_linux_blit(gui);
    }
    else
    {
        XUnmapWindow(gui->dpy, gui->win);
    }
    pthread_mutex_unlock(&gui->lock);
}

void cplug_setScaleFactor(void *userGUI, float scale)
{
    PdGuiLinux *gui = (PdGuiLinux *)userGUI;
    if (!gui || !(scale > 0.0f)) return;
    pthread_mutex_lock(&gui->lock);
    gui->common.scale = scale;
    pd_gui_fb_resize(&gui->common, gui->common.logical_w, gui->common.logical_h);
    if (gui->dpy && gui->has_window)
    {
        XResizeWindow(gui->dpy, gui->win, (unsigned int)gui->common.fb_w, (unsigned int)gui->common.fb_h);
        pd_gui_draw_now(&gui->common);
        pd_linux_blit(gui);
    }
    pthread_mutex_unlock(&gui->lock);
}

void cplug_getSize(void *userGUI, uint32_t *width, uint32_t *height)
{
    PdGuiLinux *gui = (PdGuiLinux *)userGUI;
    if (!gui) { *width = PD_GUI_DEFAULT_W; *height = PD_GUI_DEFAULT_H; return; }
    *width = (uint32_t)gui->common.logical_w;
    *height = (uint32_t)gui->common.logical_h;
}

void cplug_checkSize(void *userGUI, uint32_t *width, uint32_t *height)
{
    (void)userGUI;
    if (*width < PD_GUI_MIN_W) *width = PD_GUI_MIN_W;
    if (*height < PD_GUI_MIN_H) *height = PD_GUI_MIN_H;
    if (*width > PD_GUI_MAX_W) *width = PD_GUI_MAX_W;
    if (*height > PD_GUI_MAX_H) *height = PD_GUI_MAX_H;
}

bool cplug_setSize(void *userGUI, uint32_t width, uint32_t height)
{
    PdGuiLinux *gui = (PdGuiLinux *)userGUI;
    if (!gui) return false;
    pthread_mutex_lock(&gui->lock);
    if (!pd_gui_fb_resize(&gui->common, (int)width, (int)height))
    {
        pthread_mutex_unlock(&gui->lock);
        return false;
    }
    if (gui->dpy && gui->has_window)
    {
        XResizeWindow(gui->dpy, gui->win, (unsigned int)gui->common.fb_w, (unsigned int)gui->common.fb_h);
        pd_gui_draw_now(&gui->common);
        pd_linux_blit(gui);
    }
    pthread_mutex_unlock(&gui->lock);
    return true;
}
