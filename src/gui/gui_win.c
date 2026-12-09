/*
 * gui_win.c - Windows editor backend: child HWND hosting the shared
 * software-rendered framebuffer editor.
 */

#include <windows.h>
#include <windowsx.h>

#include "pd_gui_internal.h"

typedef struct PdGuiWin
{
    PdGuiCommon common;
    HWND hwnd;
    char class_name[64];
    int timer_on;
} PdGuiWin;

#define MY_TIMER_ID 1

static volatile long pd_win_class_counter;

static LRESULT CALLBACK pd_win_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    PdGuiWin *gui = (PdGuiWin *)GetWindowLongPtrA(hwnd, GWLP_USERDATA);
    switch (msg)
    {
    case WM_PAINT:
    {
        PAINTSTRUCT paint;
        HDC dc;
        BITMAPINFO info;
        if (!gui) break;
        pd_gui_draw_now(&gui->common);
        dc = BeginPaint(hwnd, &paint);
        memset(&info, 0, sizeof info);
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = gui->common.fb_w;
        info.bmiHeader.biHeight = -(LONG)gui->common.fb_h;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        StretchDIBits(dc, 0, 0, gui->common.fb_w, gui->common.fb_h,
                      0, 0, gui->common.fb_w, gui->common.fb_h,
                      gui->common.fb, &info, DIB_RGB_COLORS, SRCCOPY);
        EndPaint(hwnd, &paint);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        if (!gui || wp == SIZE_MINIMIZED) break;
        if (LOWORD(lp) > 0 && HIWORD(lp) > 0)
        {
            int lw = (int)(LOWORD(lp) / gui->common.scale);
            int lh = (int)(HIWORD(lp) / gui->common.scale);
            if (lw != gui->common.logical_w || lh != gui->common.logical_h)
            {
                pd_gui_fb_resize(&gui->common, lw, lh);
                InvalidateRect(hwnd, NULL, FALSE);
            }
        }
        return 0;
    case WM_MOUSEMOVE:
        if (gui) pd_editor_motion(gui->common.ed, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        break;
    case WM_LBUTTONDOWN:
        if (gui)
        {
            SetCapture(hwnd);
            pd_editor_mouse(gui->common.ed, GET_X_LPARAM(lp), GET_Y_LPARAM(lp), 1, 1);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        break;
    case WM_LBUTTONUP:
        if (gui)
        {
            ReleaseCapture();
            pd_editor_mouse(gui->common.ed, GET_X_LPARAM(lp), GET_Y_LPARAM(lp), 1, 0);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        break;
    case WM_MOUSEWHEEL:
        if (gui)
        {
            POINT pt;
            pt.x = GET_X_LPARAM(lp); pt.y = GET_Y_LPARAM(lp);
            ScreenToClient(hwnd, &pt);
            pd_editor_scroll(gui->common.ed, pt.x, pt.y, (int)(GET_WHEEL_DELTA_WPARAM(wp) / 120));
            InvalidateRect(hwnd, NULL, FALSE);
        }
        break;
    case WM_TIMER:
        if (gui && pd_editor_tick(gui->common.ed))
            InvalidateRect(hwnd, NULL, FALSE);
        break;
    case WM_CHAR:
        if (gui && wp >= 32 && wp < 127) pd_editor_char(gui->common.ed, (int)wp);
        break;
    case WM_KEYDOWN:
    case WM_KEYUP:
    {
        int down = msg == WM_KEYDOWN;
        int code = -1;
        if (!gui) break;
        switch (wp)
        {
        case VK_BACK: code = 8; break;
        case VK_TAB: code = 9; break;
        case VK_RETURN: code = 13; break;
        case VK_ESCAPE: code = 27; break;
        case VK_SPACE: if (down) code = 32; break;
        case VK_HOME: code = PD_KEY_HOME; break;
        case VK_END: code = PD_KEY_END; break;
        case VK_LEFT: code = PD_KEY_LEFT; break;
        case VK_RIGHT: code = PD_KEY_RIGHT; break;
        case VK_UP: code = PD_KEY_UP; break;
        case VK_DOWN: code = PD_KEY_DOWN; break;
        case VK_PRIOR: code = PD_KEY_PAGEUP; break;
        case VK_NEXT: code = PD_KEY_PAGEDOWN; break;
        case VK_DELETE: code = PD_KEY_DELETE; break;
        default:
            if ((wp >= '0' && wp <= '9') || (wp >= 'A' && wp <= 'Z')) code = (int)wp;
            break;
        }
        if (code >= 0)
        {
            pd_editor_key(gui->common.ed, code, down);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        break;
    }
    case WM_SETFOCUS:
        if (gui) SetFocus(hwnd);
        break;
    default:
        break;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void pd_win_grab_keyboard(void *gui_, int grab)
{
    PdGuiWin *gui = (PdGuiWin *)gui_;
    if (!gui || !gui->hwnd) return;
    if (grab) SetFocus(gui->hwnd);
    /* releasing focus is handled by the host moving focus elsewhere */
}

void *cplug_createGUI(void *userPlugin)
{
    PdGuiWin *gui = (PdGuiWin *)calloc(1, sizeof *gui);
    WNDCLASSEXA wc;
    long n;
    if (!gui) return NULL;
    pd_gui_common_init(&gui->common, (PdPlugin *)userPlugin);
    pd_plugin_set_gui((PdPlugin *)userPlugin, gui, pd_win_grab_keyboard);
    if (!gui->common.ed) { free(gui); return NULL; }

    n = InterlockedIncrement(&pd_win_class_counter);
    snprintf(gui->class_name, sizeof gui->class_name, "PhysicalDrummerGui%ld", n);
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = pd_win_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.lpszClassName = gui->class_name;
    if (!RegisterClassExA(&wc))
    {
        pd_gui_common_destroy(&gui->common);
        free(gui);
        return NULL;
    }
    gui->hwnd = CreateWindowExA(0, gui->class_name, "Physical Drummer",
                                WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                                0, 0, gui->common.fb_w, gui->common.fb_h,
                                GetDesktopWindow(), NULL, GetModuleHandleA(NULL), NULL);
    if (!gui->hwnd)
    {
        UnregisterClassA(gui->class_name, GetModuleHandleA(NULL));
        pd_gui_common_destroy(&gui->common);
        free(gui);
        return NULL;
    }
    SetWindowLongPtrA(gui->hwnd, GWLP_USERDATA, (LONG_PTR)gui);
    return gui;
}

void cplug_destroyGUI(void *userGUI)
{
    PdGuiWin *gui = (PdGuiWin *)userGUI;
    if (!gui) return;
    if (gui->timer_on) KillTimer(gui->hwnd, MY_TIMER_ID);
    SetWindowLongPtrA(gui->hwnd, GWLP_USERDATA, 0);
    DestroyWindow(gui->hwnd);
    UnregisterClassA(gui->class_name, GetModuleHandleA(NULL));
    pd_gui_common_destroy(&gui->common);
    free(gui);
}

void cplug_setParent(void *userGUI, void *hwnd_or_nsview)
{
    PdGuiWin *gui = (PdGuiWin *)userGUI;
    if (!gui) return;
    if (gui->timer_on)
    {
        KillTimer(gui->hwnd, MY_TIMER_ID);
        gui->timer_on = 0;
    }
    if (hwnd_or_nsview)
    {
        SetParent(gui->hwnd, (HWND)hwnd_or_nsview);
        SetTimer(gui->hwnd, MY_TIMER_ID, 33, NULL);
        gui->timer_on = 1;
        ShowWindow(gui->hwnd, gui->common.visible ? SW_SHOW : SW_HIDE);
        InvalidateRect(gui->hwnd, NULL, FALSE);
    }
    else
    {
        SetParent(gui->hwnd, GetDesktopWindow());
    }
}

void cplug_setVisible(void *userGUI, bool visible)
{
    PdGuiWin *gui = (PdGuiWin *)userGUI;
    if (!gui) return;
    gui->common.visible = visible;
    ShowWindow(gui->hwnd, visible ? SW_SHOW : SW_HIDE);
    if (visible) InvalidateRect(gui->hwnd, NULL, FALSE);
}

/* Steinberg VirtualKeyCodes (pluginterfaces/base/keycodes.h):
   KEY_BACK=1 TAB=2 CLEAR=3 RETURN=4 PAUSE=5 ESCAPE=6 SPACE=7 NEXT=8
   END=9 HOME=10 LEFT=11 UP=12 RIGHT=13 DOWN=14 PAGEUP=15 PAGEDOWN=16
   ENTER=19 INSERT=21 DELETE=22; ASCII letters/digits = char+128. */
bool cplug_guiKey(void *userGUI, uint16_t key_char, int32_t key_code, int32_t modifiers, bool down)
{
    PdGuiWin *gui = (PdGuiWin *)userGUI;
    int code = -1;
    int is_char = 0;
    (void)modifiers;
    if (!gui || !gui->common.ed) return false;
    if (key_char >= 32 && key_char < 127) { is_char = 1; code = (int)key_char; }
    else if (key_code >= 128) { code = key_code - 128 + '0'; is_char = code >= '0' && code <= '9' || code >= 'A' && code <= 'Z'; }
    else
    {
        switch (key_code)
        {
        case 1: code = 8; break;
        case 2: code = 9; break;
        case 4: case 19: code = 13; break;
        case 6: code = 27; break;
        case 7: code = 32; break;
        case 8: code = PD_KEY_PAGEDOWN; break;
        case 9: code = PD_KEY_END; break;
        case 10: code = PD_KEY_HOME; break;
        case 11: code = PD_KEY_LEFT; break;
        case 12: code = PD_KEY_UP; break;
        case 13: code = PD_KEY_RIGHT; break;
        case 14: code = PD_KEY_DOWN; break;
        case 15: code = PD_KEY_PAGEUP; break;
        case 16: code = PD_KEY_PAGEDOWN; break;
        case 22: code = PD_KEY_DELETE; break;
        default: break;
        }
    }
    if (code < 0) return false;
    if (down && is_char) pd_editor_char(gui->common.ed, code);
    pd_editor_key(gui->common.ed, code, down);
    if (gui->hwnd) InvalidateRect(gui->hwnd, NULL, FALSE);
    return true;
}

void cplug_setScaleFactor(void *userGUI, float scale)
{
    PdGuiWin *gui = (PdGuiWin *)userGUI;
    if (!gui || !(scale > 0.0f)) return;
    gui->common.scale = scale;
    pd_gui_fb_resize(&gui->common, gui->common.logical_w, gui->common.logical_h);
    SetWindowPos(gui->hwnd, NULL, 0, 0, gui->common.fb_w, gui->common.fb_h,
                 SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOMOVE);
    InvalidateRect(gui->hwnd, NULL, FALSE);
}

void cplug_getSize(void *userGUI, uint32_t *width, uint32_t *height)
{
    PdGuiWin *gui = (PdGuiWin *)userGUI;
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
    PdGuiWin *gui = (PdGuiWin *)userGUI;
    BOOL ok;
    if (!gui) return false;
    if (!pd_gui_fb_resize(&gui->common, (int)width, (int)height)) return false;
    ok = SetWindowPos(gui->hwnd, NULL, 0, 0, gui->common.fb_w, gui->common.fb_h,
                      SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOMOVE);
    InvalidateRect(gui->hwnd, NULL, FALSE);
    return ok != FALSE;
}
