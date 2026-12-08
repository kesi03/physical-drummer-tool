#ifndef PD_GUI_INTERNAL_H
#define PD_GUI_INTERNAL_H

/* Shared by the per-platform GUI backends (gui_win.c / gui_macos.c /
   gui_linux.c). Each backend implements the cplug GUI entry points,
   owns the framebuffer and forwards input to the editor. */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "cplug.h"
#include "pd_plugin_internal.h"
#include "pd_editor.h"

#define PD_GUI_DEFAULT_W 880
#define PD_GUI_DEFAULT_H 640
#define PD_GUI_MIN_W     640
#define PD_GUI_MIN_H     460
#define PD_GUI_MAX_W     1600
#define PD_GUI_MAX_H     1200

typedef struct PdGuiCommon
{
    PdPlugin *plugin;
    PdEditor *ed;
    uint32_t *fb;
    int logical_w, logical_h;   /* host-facing size */
    float scale;
    int fb_w, fb_h;
    int visible;
} PdGuiCommon;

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
