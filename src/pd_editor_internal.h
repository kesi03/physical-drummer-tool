#ifndef PD_EDITOR_INTERNAL_H
#define PD_EDITOR_INTERNAL_H

#include <stdint.h>

#include "pd_editor.h"
#include "pd_patch.h"
#include "pd_engine.h"
#include "pd_params.h"

/* App version (CMake project version, generated pd_version.h). */
#if defined(__has_include) && __has_include("pd_version.h")
#include "pd_version.h"
#define PD_EDITOR_VERSION PD_VERSION
#else
#define PD_EDITOR_VERSION "dev"
#endif

/* Logical editor size (framebuffer pixels are scaled to this). */
#define ED_W 880
#define ED_H 640

/* ---- shared layout (logical pixels, draw + hit-testing agree) ---- */
/* Header: title row, then Name, Category, Programme rows. */
#define ED_TITLE_Y       8
#define ED_HDR_NAME_X    96
#define ED_HDR_NAME_Y    32
#define ED_HDR_NAME_W    330
#define ED_HDR_NAME_H    26
#define ED_CAT_X         96
#define ED_CAT_Y         64
#define ED_CAT_W         330
#define ED_CAT_H         26
#define ED_PROG_X        96
#define ED_PROG_Y        96
#define ED_PROG_W        330
#define ED_PROG_H        26
#define ED_BTN_COPY_X    446
#define ED_BTN_COPY_W    104
#define ED_BTN_Y         96
#define ED_BTN_H         26
#define ED_BTN_IMPORT_X  622
#define ED_BTN_IMPORT_W  82
#define ED_BTN_EXPORT_X  710
#define ED_BTN_EXPORT_W  82
#define ED_BTN_FW_X      798
#define ED_BTN_FW_W      72

#define ED_TAB_Y         130
#define ED_TAB_H         30
#define ED_TAB_W         120

/* pads tab */
#define ED_PADBAR_Y      170
#define ED_PADBAR_H      28
#define ED_PAD_X0        12
#define ED_PAD_Y0        206
#define ED_PAD_W         206
#define ED_PAD_H         84
#define ED_PAD_GAP       10

/* GM tab */
#define ED_GM_X          12
#define ED_GM_Y          204
#define ED_GM_W          856
#define ED_GM_H          376
#define ED_GM_COLS       5
#define ED_GM_ROW_H      27

/* effects tab */
#define ED_FX_X          12
#define ED_FX_Y          182
#define ED_FX_W          856
#define ED_FX_CARD_W     416
#define ED_FX_CARD_H     122
#define ED_FX_CARD_Y2    288
#define ED_FX_CARD_Y3    394
#define ED_FX_SLIDER_ROW 24

/* presets tab */
#define ED_PRE_Y         172
#define ED_PRE_GROUP_H   24
#define ED_PRE_BTN_H     30
#define ED_LIB_Y         484
#define ED_LIB_H         136

/* copy-preset dialog */
#define ED_CP_X          240
#define ED_CP_Y          200
#define ED_CP_W          400
#define ED_CP_H          180

/* dialogs */
#define ED_DZ_X          140
#define ED_DZ_Y          60
#define ED_DZ_W          600
#define ED_DZ_H          560
#define ED_PD_X          90
#define ED_PD_Y          60
#define ED_PD_W          700
#define ED_PD_H          520

#define ED_FB_X          180
#define ED_FB_Y          110
#define ED_FB_W          520
#define ED_FB_H          420

/* designer slider fields */
enum
{
    DF_FREQ, DF_P1, DF_P2, DF_PAN, DF_LEVEL, DF_ENS,
    DF_GW, DF_GH, DF_GD, DF_WALL, DF_TENSION, DF_DAMP, DF_STRIKE, DF_WIRES,
    DF_CYMDIAM, DF_CYMTHICK, DF_CYMBELL, DF_CYMWASH, DF_CYMSTRIKE,
    DF_PERCSIZE, DF_PERCDAMP, DF_PERCSTRIKE,
    DF_COUNT
};

enum { FB_NONE, FB_IMPORT, FB_EXPORT_JSON, FB_EXPORT_BIN };
enum { TF_NONE, TF_PATCHNAME, TF_PADNAME, TF_FBDIR, TF_FBFNAME, TF_PADTITLE, TF_COPYNAME };
enum { DRAG_NONE, DRAG_SLIDER_PARAM, DRAG_SLIDER_FIELD };
enum { TAB_PRESETS, TAB_PADS, TAB_GM, TAB_EFFECTS, TAB_COUNT };
enum { DLG_NONE, DLG_DRUM, DLG_PHYS, DLG_COPY };

typedef struct PdDirEntry
{
    char name[256];
    int is_dir;
} PdDirEntry;

/* dropdown (combo) widgets: click opens a list overlay */
enum { DD_NONE, DD_KIND, DD_PADINST, DD_PROGRAM, DD_CATEGORY, DD_MATERIAL, DD_SHAPE,
       DD_CYM_PROFILE, DD_CYM_MATERIAL, DD_MODAL_P1, DD_MEMB_P2, DD_CYM_P1, DD_PERC_MATERIAL, DD_COPYCAT };
/* firmware buildPadInstruments(): 47 GM + 144 factory pads + 11+11+8+11
 * physical + 13 geometry + 17 designer voices = 262, plus group headings */
enum { DD_MAX_ITEMS = 320 };

typedef struct PdEditor
{
    PdInstance *inst;
    PdEditorHost host;

    int fb_w, fb_h;
    float params[PD_PAR_COUNT];
    PDPatch patch;              /* captured mirror for names/category */

    int tab;                    /* TAB_* */
    int dialog;                 /* DLG_* */
    int dd_open;                /* DD_* (0 = none) */
    int dd_scroll;              /* first visible row of an open dropdown */
    int dd_dragging;            /* scrollbar drag in progress */

    int sel_pad;
    PDDesignSlot cur;           /* working design for sel_pad */
    int cur_designed;
    int kb_pad;                 /* keyboard-program keys: last note, -1 none */

    int drag_kind;
    int drag_id;                /* param id or DF field */
    float drag_track_x0, drag_track_x1;
    int last_click_tick;
    int last_click_id;

    int mouse_x, mouse_y;
    int mouse_down;
    int pressed_pad;            /* pad being held for audition, -1 none */
    int flash[16];
    int tick_count;

    int gm_scroll;
    int gm_pressed_row;

    int phys_family;            /* 0 drums, 1 cymbals, 2 metals, 3 percussion */
    int phys_item;              /* index into the family list */
    /* Committed physical-preset provenance per pad (firmware d.phys.id):
       the preset name a kind16/17 pad's design came from. Display-name
       resolution uses it so designer value tweaks never rename a pad.
       phys_draft_name is the open designer's uncommitted draft preset,
       promoted to phys_name[sel_pad] by the next commit (push_cur). */
    char phys_name[16][40];
    char phys_draft_name[40];
    int phys_draft_valid;
    int phys_scroll;            /* preset-list rows */
    int phys_rscroll;           /* right-column scroll (px) */
    int phys_perc_size_tenths;  /* 0 = use preset size */
    float phys_perc_size, phys_perc_damp, phys_perc_strike;
    int phys_perc_material;

    int focus;                  /* TF_* */
    char patch_name_buf[PD_PATCH_NAME_MAX];
    char pad_name_buf[PD_PAD_NAME_MAX];
    char pad_title_buf[PD_PAD_NAME_MAX];
    char copy_name_buf[PD_PATCH_NAME_MAX];
    int copy_category;          /* -1 = current */
    char clip_text[8192];       /* copied preset JSON (for status display) */

    int fb_mode;                /* FB_* */
    char fb_dir[512];
    char fb_name[256];
    PdDirEntry *fb_entries;
    int fb_count, fb_cap;
    int fb_scroll;
    int fb_sel;

    char status[128];
    int status_ticks;
} PdEditor;

typedef struct PdRect { float x, y, w, h; } PdRect;

/* ---- framebuffer rasterizer (pd_editor_draw.c) --------------------------- */

typedef struct { uint32_t *px; int w, h; float sx, sy; } PdFB;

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
void pd_fb_text_wrap(PdFB *fb, float x, float y_top, float max_w, float line_h, float size, uint32_t color, const char *s);

/* ---- kind tables shared with the draw code ---------------------------------- */

typedef struct KindSpec
{
    const char *name;            /* display name (dropdown) */
    const char *freq_label;      /* "" = hide freq */
    float fmin, fmax;
    const char *p1_label;
    float p1min, p1max;
    int p1mode;                  /* 0 hide, 1 slider, 2 dropdown options */
    const char *p2_label;
    float p2min, p2max;
    int p2mode;
    const char *help;
} KindSpec;
const KindSpec *pd_editor_kind_spec(int kind);
int pd_editor_kind_dd_count(int kind, int which);          /* which: 1 = p1, 2 = p2 */
const char *pd_editor_kind_dd_name(int kind, int which, int idx);
float pd_editor_kind_dd_value(int kind, int which, int idx);

/* ---- shared editor logic (pd_editor.c) --------------------------------------- */

void pd_editor_sync_params(PdEditor *ed);
void pd_editor_load_pad(PdEditor *ed, int pad);
void pd_editor_push_cur(PdEditor *ed);
const PdParamDef *pd_editor_param(int id);
float pd_editor_field_get(PdEditor *ed, int field);
void pd_editor_field_set(PdEditor *ed, int field, float v);
void pd_editor_field_range(PdEditor *ed, int field, float *mn, float *mx);
const char *pd_editor_field_label(int field);
void pd_editor_set_status(PdEditor *ed, const char *msg);
float pd_editor_to_logical_x(PdEditor *ed, int px);
float pd_editor_to_logical_y(PdEditor *ed, int py);
const char *pd_editor_pad_display_name(PdEditor *ed, int pad);
int pd_editor_pad_is_edited(PdEditor *ed, int pad);
void pd_editor_set_program(PdEditor *ed, int prog);
int pd_editor_inst_index_for_pad(PdEditor *ed, int pad);

#endif
