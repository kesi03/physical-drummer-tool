#ifndef PD_GUI_INTERNAL_H
#define PD_GUI_INTERNAL_H

/* Shared by the per-platform GUI backends (gui_win.c / gui_macos.c /
   gui_linux.c). Each backend implements the cplug GUI entry points,
   owns the framebuffer and forwards input to the editor. */

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cplug.h"
#include "pd_plugin_internal.h"
#include "pd_editor.h"

/* Milliseconds (wall clock); used only for duplicate-char suppression. */
static inline uint64_t pd_gui_now_ms(void)
{
    struct timespec ts;
    if (timespec_get(&ts, TIME_UTC) == 0) return 0;
    return (uint64_t)ts.tv_sec * 1000ull + (uint64_t)(ts.tv_nsec / 1000000);
}

/* Append a line to the key-event log: %TEMP%\physical-drummer-keys.log
   (or $PD_KEY_LOG; set PD_KEY_LOG=0 to disable). Hosts route keyboard
   input very differently (VST3 onKeyDown vs OS focus vs neither), and
   this log is what proves which path a given host actually delivers
   when a text field appears dead. */
static inline void pd_gui_keylog(const char *fmt, ...)
{
    char path[1024];
    const char *env = getenv("PD_KEY_LOG");
    FILE *f;
    va_list ap;
    if (env && env[0] == '0' && !env[1]) return;
    if (env && env[0]) { snprintf(path, sizeof path, "%s", env); }
    else
    {
#if defined(_WIN32)
        char tmp[512];
        DWORD n = GetTempPathA((DWORD)sizeof tmp, tmp);
        if (n == 0 || n >= sizeof tmp) snprintf(path, sizeof path, "physical-drummer-keys.log");
        else snprintf(path, sizeof path, "%sphysical-drummer-keys.log", tmp);
#else
        const char *td = getenv("TMPDIR");
        if (!td || !td[0]) td = "/tmp";
        snprintf(path, sizeof path, "%s/physical-drummer-keys.log", td);
#endif
    }
    f = fopen(path, "a");
    if (!f) return;
    fprintf(f, "[%llu] ", (unsigned long long)pd_gui_now_ms());
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

/* Default host-facing window size: 1.5x the 880x640 logical layout.
   The editor rasterizes at framebuffer resolution, so larger windows
   (initial or host-resized within [MIN,MAX]) stay crisp. */
#define PD_GUI_DEFAULT_W 1320
#define PD_GUI_DEFAULT_H 960
#define PD_GUI_MIN_W     640
#define PD_GUI_MIN_H     460
#define PD_GUI_MAX_W     1920
#define PD_GUI_MAX_H     1440

typedef struct PdGuiCommon
{
    PdPlugin *plugin;
    PdEditor *ed;
    uint32_t *fb;
    int logical_w, logical_h;   /* host-facing size */
    float scale;
    int fb_w, fb_h;
    int visible;
    /* Last char delivered via the VST3 onKeyDown route, for duplicate
       suppression when the host ALSO delivers the native OS char
       (WM_CHAR / keyDown: / XLookupString) for the same keystroke. */
    int vst3_char;
    uint64_t vst3_char_ms;
} PdGuiCommon;

static inline void pd_gui_note_vst3_char(PdGuiCommon *g, int c)
{
    g->vst3_char = c;
    g->vst3_char_ms = pd_gui_now_ms();
}

/* 1 (and clears the record) when `c` was just delivered via VST3. */
static inline int pd_gui_is_dup_char(PdGuiCommon *g, int c)
{
    if (g->vst3_char == c && g->vst3_char_ms &&
        pd_gui_now_ms() - g->vst3_char_ms < 120)
    {
        g->vst3_char = 0;
        g->vst3_char_ms = 0;
        return 1;
    }
    return 0;
}

static inline int pd_gui_fb_resize(PdGuiCommon *g, int logical_w, int logical_h)
{
    int nw, nh;
    uint32_t *nfb;
    if (logical_w < 16 || logical_h < 16) return 0;
    nw = (int)(logical_w * g->scale + 0.5f);
    nh = (int)(logical_h * g->scale + 0.5f);
    if (nw == g->fb_w && nh == g->fb_h && g->fb) return 1;
    nfb = (uint32_t *)realloc(g->fb, sizeof(uint32_t) * (size_t)nw * (size_t)nh);
    if (!nfb) return 0;
    g->fb = nfb;
    g->fb_w = nw;
    g->fb_h = nh;
    g->logical_w = logical_w;
    g->logical_h = logical_h;
    pd_editor_resize(g->ed, nw, nh);
    return 1;
}

static inline void pd_gui_common_init(PdGuiCommon *g, PdPlugin *plugin)
{
    PdEditorHost host;
    memset(g, 0, sizeof *g);
    g->plugin = plugin;
    g->logical_w = PD_GUI_DEFAULT_W;
    g->logical_h = PD_GUI_DEFAULT_H;
    g->scale = 1.0f;
    host = pd_plugin_editor_host(plugin);
    g->ed = pd_editor_create(pd_plugin_instance(plugin), &host);
    pd_gui_fb_resize(g, g->logical_w, g->logical_h);
}

/* Frees the editor + framebuffer only. The caller owns the enclosing
 * Gul struct (common is embedded by value) and must free that itself —
 * freeing g here was a double-free (crash on window close in Reason). */
static inline void pd_gui_common_destroy(PdGuiCommon *g)
{
    if (!g) return;
    pd_editor_destroy(g->ed);
    free(g->fb);
    g->ed = NULL;
    g->fb = NULL;
}

static inline void pd_gui_draw_now(PdGuiCommon *g)
{
    if (g->ed && g->fb && g->fb_w > 0 && g->fb_h > 0)
        pd_editor_draw(g->ed, g->fb, g->fb_w, g->fb_h);
}

#endif
