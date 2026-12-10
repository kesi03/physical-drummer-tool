/*
 * gui_macos.c - macOS editor backend in pure C via the Objective-C
 * runtime: an NSView subclass is built dynamically, drawing blits the
 * shared framebuffer through CGImage, events are translated to the
 * editor. No Objective-C source files.
 */

/* Pure C: <Foundation/Foundation.h> needs Objective-C mode (@interface),
 * so pull only CoreGraphics/CoreFoundation (C APIs) and reproduce the
 * handful of AppKit geometry/BOOL typedefs with identical layout. */
#include <CoreGraphics/CoreGraphics.h>
#include <CoreFoundation/CoreFoundation.h>
#include <objc/runtime.h>
#include <objc/message.h>

/* BOOL/YES/NO/nil come from <objc/objc.h> (via runtime.h); CoreGraphics
 * geometry types double as CGPoint/CGSize/CGRect. */
#ifndef YES
#define YES 1
#endif
#ifndef NO
#define NO 0
#endif
#ifndef nil
#define nil NULL
#endif

#include "pd_gui_internal.h"

typedef struct PdGuiMac
{
    PdGuiCommon common;
    id view;
    CFRunLoopTimerRef timer;
} PdGuiMac;

/* view -> PdGuiMac* map. (object_get/setAssociatedObject are not
   exported for pure-C linkage on this SDK, so keep a tiny table.) */
typedef struct PdViewBinding { id view; PdGuiMac *gui; } PdViewBinding;
static PdViewBinding g_bindings[64];
static int g_binding_count;

static PdGuiMac *pd_gui_of(id self)
{
    int i;
    for (i = 0; i < g_binding_count; i++)
        if (g_bindings[i].view == self) return g_bindings[i].gui;
    return NULL;
}

static void pd_gui_bind(id view, PdGuiMac *gui)
{
    int i;
    for (i = 0; i < g_binding_count; i++)
        if (g_bindings[i].view == view) { g_bindings[i].gui = gui; return; }
    if (g_binding_count < (int)(sizeof g_bindings / sizeof g_bindings[0]))
    {
        g_bindings[g_binding_count].view = view;
        g_bindings[g_binding_count].gui = gui;
        g_binding_count++;
    }
}

static void pd_gui_unbind(id view)
{
    int i;
    for (i = 0; i < g_binding_count; i++)
    {
        if (g_bindings[i].view == view)
        {
            g_bindings[i] = g_bindings[g_binding_count - 1];
            g_binding_count--;
            return;
        }
    }
}

/* ---- view methods ----------------------------------------------------------- */

static void pdview_drawRect(id self, SEL _cmd, CGRect rect)
{
    PdGuiMac *gui = pd_gui_of(self);
    id ctx_obj;
    CGContextRef cg;
    CGColorSpaceRef cs;
    CGDataProviderRef prov;
    CGImageRef img;
    CGRect bounds;
    (void)_cmd; (void)rect;
    if (!gui || !gui->common.fb) return;
    pd_gui_draw_now(&gui->common);

    ctx_obj = ((id (*)(Class, SEL))objc_msgSend)(objc_getClass("NSGraphicsContext"),
                                                 sel_registerName("currentContext"));
    if (!ctx_obj) return;
    cg = (CGContextRef)((void *(*)(id, SEL))objc_msgSend)(ctx_obj, sel_registerName("CGContext"));
    if (!cg) return;

    cs = CGColorSpaceCreateDeviceRGB();
    prov = CGDataProviderCreateWithData(NULL, gui->common.fb,
                                        (size_t)gui->common.fb_w * (size_t)gui->common.fb_h * 4, NULL);
    img = CGImageCreate((size_t)gui->common.fb_w, (size_t)gui->common.fb_h, 8, 32,
                        (size_t)gui->common.fb_w * 4, cs,
                        kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst,
                        prov, NULL, NO, kCGRenderingIntentDefault);
    bounds = ((CGRect (*)(id, SEL))objc_msgSend)(self, sel_registerName("bounds"));
    if (img) CGContextDrawImage(cg, *(CGRect *)&bounds, img);
    if (img) CGImageRelease(img);
    CGDataProviderRelease(prov);
    CGColorSpaceRelease(cs);
}

static void pd_view_point(PdGuiMac *gui, id self, id event, int *out_x, int *out_y)
{
    CGPoint loc = ((CGPoint (*)(id, SEL))objc_msgSend)(event, sel_registerName("locationInWindow"));
    CGPoint p = ((CGPoint (*)(id, SEL, CGPoint, id))objc_msgSend)(self, sel_registerName("convertPoint:fromView:"), loc, nil);
    *out_x = (int)(p.x * gui->common.scale + 0.5);
    *out_y = (int)(p.y * gui->common.scale + 0.5);
}

static void pdview_mouseDown(id self, SEL _cmd, id event)
{
    PdGuiMac *gui = pd_gui_of(self);
    id win;
    int x, y;
    (void)_cmd;
    if (!gui) return;
    win = ((id (*)(id, SEL))objc_msgSend)(self, sel_registerName("window"));
    if (win) ((void (*)(id, SEL, id))objc_msgSend)(win, sel_registerName("makeFirstResponder:"), self);
    pd_view_point(gui, self, event, &x, &y);
    pd_editor_mouse(gui->common.ed, x, y, 1, 1);
    ((void (*)(id, SEL, BOOL))objc_msgSend)(self, sel_registerName("setNeedsDisplay:"), YES);
}

static void pdview_mouseUp(id self, SEL _cmd, id event)
{
    PdGuiMac *gui = pd_gui_of(self);
    int x, y;
    (void)_cmd;
    if (!gui) return;
    pd_view_point(gui, self, event, &x, &y);
    pd_editor_mouse(gui->common.ed, x, y, 1, 0);
    ((void (*)(id, SEL, BOOL))objc_msgSend)(self, sel_registerName("setNeedsDisplay:"), YES);
}

static void pdview_mouseMoved(id self, SEL _cmd, id event)
{
    PdGuiMac *gui = pd_gui_of(self);
    int x, y;
    (void)_cmd;
    if (!gui) return;
    pd_view_point(gui, self, event, &x, &y);
    pd_editor_motion(gui->common.ed, x, y);
}

static void pdview_scrollWheel(id self, SEL _cmd, id event)
{
    PdGuiMac *gui = pd_gui_of(self);
    int x, y, lines;
    double dy;
    (void)_cmd;
    if (!gui) return;
    dy = ((double (*)(id, SEL))objc_msgSend)(event, sel_registerName("deltaY"));
    lines = (int)(dy + (dy >= 0 ? 0.5 : -0.5));
    if (lines == 0) lines = dy > 0 ? 1 : -1;
    if (lines > 3) lines = 3;
    if (lines < -3) lines = -3;
    pd_view_point(gui, self, event, &x, &y);
    pd_editor_scroll(gui->common.ed, x, y, lines);
    ((void (*)(id, SEL, BOOL))objc_msgSend)(self, sel_registerName("setNeedsDisplay:"), YES);
}

static int pd_map_char(unsigned int c, int *is_char)
{
    *is_char = 0;
    switch (c)
    {
    case 0xF700: return PD_KEY_UP;      /* NSUpArrowFunctionKey */
    case 0xF701: return PD_KEY_DOWN;
    case 0xF702: return PD_KEY_LEFT;
    case 0xF703: return PD_KEY_RIGHT;
    case 0xF729: return PD_KEY_HOME;
    case 0xF72B: return PD_KEY_END;
    case 0xF72C: return PD_KEY_PAGEUP;
    case 0xF72D: return PD_KEY_PAGEDOWN;
    case 0xF728: return PD_KEY_DELETE;
    case 13:
    case 10: return 13;
    case 27: return 27;
    case 0x7F: return 8;
    case '\t': return 9;
    default:
        if (c >= 32 && c < 127) { *is_char = 1; return (int)c; }
        return -1;
    }
}

static void pd_handle_key(PdGuiMac *gui, id event, int down)
{
    id chars;
    unsigned long len;
    unsigned int c;
    int is_char = 0, code;
    if (!gui) return;
    chars = ((id (*)(id, SEL))objc_msgSend)(event, sel_registerName("charactersIgnoringModifiers"));
    if (!chars) return;
    len = ((unsigned long (*)(id, SEL))objc_msgSend)(chars, sel_registerName("length"));
    if (len == 0) return;
    c = (unsigned int)((unsigned short (*)(id, SEL, unsigned long))objc_msgSend)(chars, sel_registerName("characterAtIndex:"), 0UL);
    code = pd_map_char(c, &is_char);
    pd_gui_keylog("mac key%s char=%u code=%d is_char=%d textfocus=%d",
                  down ? "Down" : "Up", c, code, is_char,
                  pd_editor_has_text_focus(gui->common.ed));
    if (code < 0) return;
    /* charactersIgnoringModifiers strips Shift: while editing, the
       real character arrives via pd_editor_char below; feeding the
       unshifted code to pd_editor_key played pads instead. */
    if (!(down && is_char && pd_editor_has_text_focus(gui->common.ed)))
        pd_editor_key(gui->common.ed, code, down);
    if (down && is_char)
    {
        if (pd_gui_is_dup_char(&gui->common, (int)c))
            pd_gui_keylog("mac char %u dup-suppressed (already via VST3)", c);
        else
            pd_editor_char(gui->common.ed, (int)c);
    }
    ((void (*)(id, SEL, BOOL))objc_msgSend)(gui->view, sel_registerName("setNeedsDisplay:"), YES);
}

bool cplug_guiFocus(void *userGUI, bool focused)
{
    PdGuiMac *gui = (PdGuiMac *)userGUI;
    pd_gui_keylog("cplug_guiFocus(%d)", focused ? 1 : 0);
    if (focused && gui && gui->view)
    {
        id win = ((id (*)(id, SEL))objc_msgSend)(gui->view, sel_registerName("window"));
        if (win)
            ((void (*)(id, SEL, id))objc_msgSend)(win, sel_registerName("makeFirstResponder:"), gui->view);
    }
    return true;
}

/* VST3 host-routed keys: mapping lives in pd_editor_map_vst3_key(). */
bool cplug_guiKey(void *userGUI, uint16_t key_char, int32_t key_code, int32_t modifiers, bool down)
{
    PdGuiMac *gui = (PdGuiMac *)userGUI;
    int is_char = 0;
    int code;
    (void)modifiers;
    if (!gui || !gui->common.ed) return false;
    code = pd_editor_map_vst3_key((int)key_char, (int)key_code, &is_char);
    pd_gui_keylog("VST3 onKey%s char=%d code=%d -> editor=%d is_char=%d textfocus=%d",
                  down ? "Down" : "Up", (int)key_char, (int)key_code, code, is_char,
                  pd_editor_has_text_focus(gui->common.ed));
    if (code < 0) return false;
    pd_editor_key(gui->common.ed, code, down);
    if (down && is_char)
    {
        pd_gui_note_vst3_char(&gui->common, code);
        pd_editor_char(gui->common.ed, code);
    }
    if (gui->view) ((void (*)(id, SEL, BOOL))objc_msgSend)(gui->view, sel_registerName("setNeedsDisplay:"), YES);
    return true;
}

static void pdview_keyDown(id self, SEL _cmd, id event)
{
    (void)_cmd;
    pd_handle_key(pd_gui_of(self), event, 1);
}

static void pdview_keyUp(id self, SEL _cmd, id event)
{
    (void)_cmd;
    pd_handle_key(pd_gui_of(self), event, 0);
}

static BOOL pdview_yes(id self, SEL _cmd) { (void)self; (void)_cmd; return YES; }

static Class pd_view_class(void)
{
    static Class cls = NULL;
    Class super;
    if (cls) return cls;
    super = objc_getClass("NSView");
    if (!super) return NULL;
    cls = objc_allocateClassPair(super, "PDGuiView", 0);
    if (!cls) return NULL;
    class_addMethod(cls, sel_registerName("drawRect:"), (IMP)pdview_drawRect,
                    "v@:{CGRect={CGPoint=dd}{CGSize=dd}}");
    class_addMethod(cls, sel_registerName("mouseDown:"), (IMP)pdview_mouseDown, "v@:@");
    class_addMethod(cls, sel_registerName("mouseUp:"), (IMP)pdview_mouseUp, "v@:@");
    class_addMethod(cls, sel_registerName("mouseMoved:"), (IMP)pdview_mouseMoved, "v@:@");
    class_addMethod(cls, sel_registerName("mouseDragged:"), (IMP)pdview_mouseMoved, "v@:@");
    class_addMethod(cls, sel_registerName("scrollWheel:"), (IMP)pdview_scrollWheel, "v@:@");
    class_addMethod(cls, sel_registerName("keyDown:"), (IMP)pdview_keyDown, "v@:@");
    class_addMethod(cls, sel_registerName("keyUp:"), (IMP)pdview_keyUp, "v@:@");
    class_addMethod(cls, sel_registerName("acceptsFirstResponder"), (IMP)pdview_yes, "B@:");
    class_addMethod(cls, sel_registerName("isFlipped"), (IMP)pdview_yes, "B@:");
    class_addMethod(cls, sel_registerName("canBecomeKeyView"), (IMP)pdview_yes, "B@:");
    objc_registerClassPair(cls);
    return cls;
}

static void pd_timer_cb(CFRunLoopTimerRef timer, void *info)
{
    PdGuiMac *gui = (PdGuiMac *)info;
    (void)timer;
    if (gui && pd_editor_tick(gui->common.ed))
        ((void (*)(id, SEL, BOOL))objc_msgSend)(gui->view, sel_registerName("setNeedsDisplay:"), YES);
}

static void pd_start_timer(PdGuiMac *gui)
{
    CFRunLoopTimerContext ctx;
    if (gui->timer) return;
    memset(&ctx, 0, sizeof ctx);
    ctx.info = gui;
    gui->timer = CFRunLoopTimerCreate(NULL, CFAbsoluteTimeGetCurrent() + 0.033, 0.033, 0, 0, pd_timer_cb, &ctx);
    if (gui->timer) CFRunLoopAddTimer(CFRunLoopGetMain(), gui->timer, kCFRunLoopCommonModes);
}

static void pd_stop_timer(PdGuiMac *gui)
{
    if (!gui->timer) return;
    CFRunLoopTimerInvalidate(gui->timer);
    CFRelease(gui->timer);
    gui->timer = NULL;
}

/* ---- cplug GUI entry points ----------------------------------------------------- */

static void pd_mac_grab_keyboard(void *gui_, int grab)
{
    PdGuiMac *gui = (PdGuiMac *)gui_;
    id win;
    if (!gui || !gui->view) return;
    pd_gui_keylog("grab_keyboard(%d)", grab);
    if (!grab) return;   /* host resigns first-responder on its own */
    win = ((id (*)(id, SEL))objc_msgSend)(gui->view, sel_registerName("window"));
    if (win)
        ((void (*)(id, SEL, id))objc_msgSend)(win, sel_registerName("makeFirstResponder:"), gui->view);
}

void *cplug_createGUI(void *userPlugin)
{
    PdGuiMac *gui = (PdGuiMac *)calloc(1, sizeof *gui);
    Class cls;
    CGRect frame;
    if (!gui) return NULL;
    pd_gui_common_init(&gui->common, (PdPlugin *)userPlugin);
    pd_plugin_set_gui((PdPlugin *)userPlugin, gui, pd_mac_grab_keyboard);
    if (!gui->common.ed) { free(gui); return NULL; }
    cls = pd_view_class();
    if (!cls) { pd_gui_common_destroy(&gui->common); free(gui); return NULL; }
    frame.origin.x = 0; frame.origin.y = 0;
    frame.size.width = gui->common.logical_w;
    frame.size.height = gui->common.logical_h;
    gui->view = ((id (*)(Class, SEL))objc_msgSend)(cls, sel_registerName("alloc"));
    gui->view = ((id (*)(id, SEL, CGRect))objc_msgSend)(gui->view, sel_registerName("initWithFrame:"), frame);
    if (!gui->view) { pd_gui_common_destroy(&gui->common); free(gui); return NULL; }
    pd_gui_bind(gui->view, gui);
    ((void (*)(id, SEL, BOOL))objc_msgSend)(gui->view, sel_registerName("setAcceptsMouseMovedEvents:"), YES);
    return gui;
}

void cplug_destroyGUI(void *userGUI)
{
    PdGuiMac *gui = (PdGuiMac *)userGUI;
    if (!gui) return;
    pd_stop_timer(gui);
    if (gui->view) pd_gui_unbind(gui->view);
    if (gui->view)
    {
        ((void (*)(id, SEL))objc_msgSend)(gui->view, sel_registerName("removeFromSuperview"));
        ((id (*)(id, SEL))objc_msgSend)(gui->view, sel_registerName("release"));
    }
    pd_gui_common_destroy(&gui->common);
    free(gui);
}

void cplug_setParent(void *userGUI, void *hwnd_or_nsview)
{
    PdGuiMac *gui = (PdGuiMac *)userGUI;
    if (!gui || !gui->view) return;
    if (hwnd_or_nsview)
    {
        ((void (*)(id, SEL, id))objc_msgSend)((id)hwnd_or_nsview, sel_registerName("addSubview:"), gui->view);
        pd_start_timer(gui);
        ((void (*)(id, SEL, BOOL))objc_msgSend)(gui->view, sel_registerName("setNeedsDisplay:"), YES);
    }
    else
    {
        pd_stop_timer(gui);
        ((void (*)(id, SEL))objc_msgSend)(gui->view, sel_registerName("removeFromSuperview"));
    }
}

void cplug_setVisible(void *userGUI, bool visible)
{
    PdGuiMac *gui = (PdGuiMac *)userGUI;
    if (!gui || !gui->view) return;
    gui->common.visible = visible;
    ((void (*)(id, SEL, BOOL))objc_msgSend)(gui->view, sel_registerName("setHidden:"), visible ? NO : YES);
    if (visible) ((void (*)(id, SEL, BOOL))objc_msgSend)(gui->view, sel_registerName("setNeedsDisplay:"), YES);
}

void cplug_setScaleFactor(void *userGUI, float scale)
{
    PdGuiMac *gui = (PdGuiMac *)userGUI;
    if (!gui || !(scale > 0.0f)) return;
    gui->common.scale = scale;
    pd_gui_fb_resize(&gui->common, gui->common.logical_w, gui->common.logical_h);
    if (gui->view) ((void (*)(id, SEL, BOOL))objc_msgSend)(gui->view, sel_registerName("setNeedsDisplay:"), YES);
}

void cplug_getSize(void *userGUI, uint32_t *width, uint32_t *height)
{
    PdGuiMac *gui = (PdGuiMac *)userGUI;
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
    PdGuiMac *gui = (PdGuiMac *)userGUI;
    CGSize sz;
    if (!gui) return false;
    if (!pd_gui_fb_resize(&gui->common, (int)width, (int)height)) return false;
    sz.width = (double)width;
    sz.height = (double)height;
    if (gui->view) ((void (*)(id, SEL, CGSize))objc_msgSend)(gui->view, sel_registerName("setFrameSize:"), sz);
    return true;
}
