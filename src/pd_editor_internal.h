#ifndef PD_EDITOR_INTERNAL_H
#define PD_EDITOR_INTERNAL_H

#include <stdint.h>

#include "pd_editor.h"
#include "pd_patch.h"
#include "pd_engine.h"
#include "pd_params.h"

#define ED_W 880
#define ED_H 640

/* Shared layout (logical pixels). Draw and hit-testing both use these. */
#define ED_HDR_NAME_X   150
#define ED_HDR_NAME_Y   8
#define ED_HDR_NAME_W   250
#define ED_HDR_NAME_H   26
#define ED_CAT_X        408
#define ED_CAT_W        190
#define ED_PROG_Y       46
#define ED_PROG_X       150
#define ED_PROG_W       280
#define ED_BTN_Y        46
#define ED_BTN_H        26
#define ED_BTN_IMPORT_X 572
#define ED_BTN_IMPORT_W 88
#define ED_BTN_EXPORT_X 666
#define ED_BTN_EXPORT_W 98
#define ED_BTN_FW_X     770
#define ED_BTN_FW_W     100
#define ED_PADS_X0      10
#define ED_PADS_Y0      92
#define ED_PAD_W        64
#define ED_PAD_H        54
#define ED_PAD_GAP      6
#define ED_DESIGN_Y     352
#define ED_KIND_Y       368
#define ED_DSLIDER_Y0   402
#define ED_SLIDER_ROW   27
#define ED_PADNAME_Y    574
#define ED_VOICE_Y0     96
#define ED_VOICE_ROW    23
#define ED_MASTER_Y     392
#define ED_OCTAVE_Y     421
#define ED_GEO_TITLE_Y  451
#define ED_GEO_STEP_Y   469
#define ED_GEO_SLIDER_Y0 497
#define ED_GEO_ROW      17
#define ED_GM_LIST_X    572
#define ED_GM_LIST_Y    112
#define ED_GM_LIST_W    298
#define ED_GM_LIST_H    518
#define ED_GM_ROW       19
#define ED_FB_X         180
#define ED_FB_Y         110
#define ED_FB_W         520
#define ED_FB_H         420

/* designer slider fields */
enum
{
    DF_FREQ, DF_P1, DF_P2, DF_PAN, DF_LEVEL, DF_ENS,
    DF_GW, DF_GH, DF_GD, DF_WALL, DF_TENSION, DF_DAMP, DF_STRIKE, DF_WIRES,
    DF_CYMDIAM, DF_CYMTHICK, DF_CYMBELL, DF_CYMWASH, DF_CYMSTRIKE,
    DF_COUNT
};

enum { FB_NONE, FB_IMPORT, FB_EXPORT_JSON, FB_EXPORT_BIN };
enum { TF_NONE, TF_PATCHNAME, TF_PADNAME, TF_FBDIR, TF_FBFNAME };
enum { DRAG_NONE, DRAG_SLIDER_PARAM, DRAG_SLIDER_FIELD, DRAG_GM_SCROLL };

typedef struct PdDirEntry
{
    char name[256];
    int is_dir;
} PdDirEntry;

struct PdEditor
{
    PdInstance *inst;
    PdEditorHost host;

    int fb_w, fb_h;
    float params[PD_PAR_COUNT];
    PDPatch patch;              /* captured mirror for names/category */

    int sel_pad;
    PDDesignSlot cur;           /* working design for sel_pad */
    int cur_designed;

    int drag_kind;
    int drag_id;                /* param id or DF field */
    float drag_start_value;
    int drag_start_x;
    float drag_track_x0, drag_track_x1;
    int last_click_tick;
    int last_click_id;

    int mouse_x, mouse_y;
    int mouse_down;
    int pressed_pad;            /* pad being held for audition, -1 none */
    int flash[16];
    int tick_count;

    int gm_scroll;              /* rows */
    int gm_pressed_row;

    int focus;                  /* TF_* */
    char patch_name_buf[PD_PATCH_NAME_MAX];
    char pad_name_buf[PD_PAD_NAME_MAX];
    int text_dirty;

    int fb_mode;                /* FB_* */
    char fb_dir[512];
    char fb_name[256];
    PdDirEntry *fb_entries;
    int fb_count, fb_cap;
    int fb_scroll;
    int fb_sel;

    char status[128];
    int status_ticks;
};

typedef struct PdRect { float x, y, w, h; } PdRect;

/* ---- framebuffer rasterizer (pd_editor_draw.c) --------------------------- */

typedef struct { uint32_t *px; int w, h; float sx, sy; } PdFB;

void pd_editor_field_range_for_draw(PdEditor *ed, int field, float *mn, float *mx);

uint32_t pd_rgb(int r, int g, int b);
uint32_t pd_rgba(int r, int g, int b, int a);

void pd_fb_fill(PdFB *fb, PdRect r, uint32_t color);
void pd_fb_fill_round(PdFB *fb, PdRect r, float rad, uint32_t color);
void pd_fb_border_round(PdFB *fb, PdRect r, float rad, float width, uint32_t color);
void pd_fb_border(PdFB *fb, PdRect r, float width, uint32_t color);
void pd_fb_blend_pixel(PdFB *fb, int x, int y, uint32_t color, float alpha);
float pd_text_width(const char *s, float size);
void pd_fb_text(PdFB *fb, float x, float y_baseline, float size, uint32_t color, const char *s);
void pd_fb_text_align(PdFB *fb, PdRect r, float size, uint32_t color, int align, const char *s);
/* align: 0 left, 1 center, 2 right (vertically centered in r) */

/* kind tables shared with the draw code */
typedef struct KindSpec
{
    float p1min, p1max, p2min, p2max;
    int p1mode, p2mode;          /* 0 hide, 1 slider, 2 integer stepper */
    int freq_shown;
    const char *help;
} KindSpec;
const KindSpec *pd_editor_kind_spec(int kind);
const char *pd_editor_stepper_name(int kind, int p1_or_p2, float value);

/* ---- shared editor logic (pd_editor.c) ----------------------------------- */

void pd_editor_sync_params(PdEditor *ed);
void pd_editor_load_pad(PdEditor *ed, int pad);
void pd_editor_push_cur(PdEditor *ed);
const PdParamDef *pd_editor_param(PdEditor *ed, int id);
float pd_editor_field_get(PdEditor *ed, int field);
void pd_editor_field_set(PdEditor *ed, int field, float v);
void pd_editor_set_status(PdEditor *ed, const char *msg);
float pd_editor_to_logical_x(PdEditor *ed, int px);
float pd_editor_to_logical_y(PdEditor *ed, int py);

#endif
