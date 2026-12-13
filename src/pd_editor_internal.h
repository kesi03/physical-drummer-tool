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
#define ED_HDR_NAME_Y    38
#define ED_HDR_NAME_W    330
#define ED_HDR_NAME_H    26
#define ED_CAT_X         96
#define ED_CAT_Y         70
#define ED_CAT_W         330
#define ED_CAT_H         26
#define ED_PROG_X        96
#define ED_PROG_Y        102
#define ED_PROG_W        330
#define ED_PROG_H        26
#define ED_BTN_COPY_X    446
#define ED_BTN_COPY_W    104
#define ED_BTN_Y         102
#define ED_BTN_H         26
/* Import/Export sit on the Name row (same Y as the Name field). */
#define ED_BTN_IMPORT_X  622
#define ED_BTN_IMPORT_W  82
#define ED_BTN_EXPORT_X  710
#define ED_BTN_EXPORT_W  82
#define ED_BTN_FW_X      798
#define ED_BTN_FW_W      72
#define ED_BTN_IO_Y      ED_HDR_NAME_Y

#define ED_TAB_Y         142
#define ED_TAB_H         30
#define ED_TAB_W         120

/* pads tab */
#define ED_PADBAR_Y      182
#define ED_PADBAR_H      28
#define ED_PAD_X0        12
#define ED_PAD_Y0        218
#define ED_PAD_W         206
#define ED_PAD_H         84
#define ED_PAD_GAP       10

/* GM tab */
#define ED_GM_X          12
#define ED_GM_Y          216
#define ED_GM_W          856
#define ED_GM_H          376
#define ED_GM_COLS       4
/* GM cells reuse the pad geometry (206x84, 10px gap): 4 cols x 4 rows
   visible, scrolled one row (4 notes) at a time over 47 notes. */
#define ED_GM_CELL_W     ED_PAD_W
#define ED_GM_CELL_H     ED_PAD_H
#define ED_GM_CELL_GAP   ED_PAD_GAP
#define ED_GM_ROW_STEP   (ED_PAD_H + ED_PAD_GAP)
#define ED_GM_ROW_H      ED_GM_ROW_STEP
/* GM paging: pages of 4 rows (16 notes). 47 notes = 3 pages. */
#define ED_GM_PAGE_ROWS  4
#define ED_GM_PAGES      3

/* effects tab */
#define ED_FX_X          12
#define ED_FX_Y          194
#define ED_FX_W          856
#define ED_FX_CARD_W     416
#define ED_FX_CARD_H     122
#define ED_FX_CARD_Y2    300
#define ED_FX_CARD_Y3    406
#define ED_FX_SLIDER_ROW 24
/* Effects cards hold a row of 3 knob cells (label+value under each knob). */
#define ED_FX_KNOB_R       20.0f
#define ED_FX_KNOB_TOP     44.0f   /* knob top offset from card top */
#define ED_FX_KNOB_CELL_W  138.0f
#define ED_FX_KNOB_CX0     69.0f   /* first cell center offset from card left */

/* presets tab */
#define ED_PRE_Y         184
#define ED_PRE_GROUP_H   24
#define ED_PRE_BTN_H     30
#define ED_LIB_Y         496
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
/* Drum Designer knob grid (dropdown rows stay full-width above it). */
#define ED_DZ_KNOB_R       20.0f
#define ED_DZ_KNOB_COLS    5
#define ED_DZ_KNOB_CELL_W  113.0f
/* Physical Designer right-column knob grid. */
#define ED_PHYS_KNOB_R       11.0f
#define ED_PHYS_KNOB_COLS    4
#define ED_PHYS_KNOB_CELL_W  102.0f
#define ED_PD_X          90
#define ED_PD_Y          12
#define ED_PD_W          700
#define ED_PD_H          616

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
enum { DRAG_NONE, DRAG_SLIDER_PARAM, DRAG_SLIDER_FIELD, DRAG_PHYS_SCROLL };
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
    int drag_knob;              /* 1 while a knob drag is active */
    float drag_start_ly;        /* logical y at knob grab */
    float drag_start_t;         /* normalized value (0..1) at knob grab */
    int last_click_tick;
    int last_click_id;

    int mouse_x, mouse_y;
    int mouse_down;
    int pressed_pad;            /* pad being held for audition, -1 none */
    int flash[16];
    unsigned midi_seen;         /* last engine note-on seq consumed (flash) */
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
    /* Unified instrument identity per pad (registry index, -1 = none).
       Set whenever a pad gets its instrument (factory, blue preset,
       Available/Physical pick, designer kind change); drives the pad
       name and image together with the slot config. */
    int pad_inst[16];
    int phys_draft_inst;        /* registry index drafted in the designers */
    int phys_registry;          /* selected registry row in the left list */
    int pad_inst_dirty[16];     /* cur diverged from pad_inst entry (fork on commit) */
    int pending_inst;           /* Available-instruments pick awaiting SET PAD (-1 none) */
    int inst_next_id;           /* unique-id counter for user instruments */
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

    /* Imported user library (session): blue preset buttons on the
       Presets tab, grouped by each patch's category. Stored patches are
       full copies; clicking applies (with edits captured back first). */
    PDPatch *user_presets;
    int user_count, user_cap;
    int user_active;            /* index into user_presets, -1 = factory/none */
} PdEditor;

typedef struct PdRect { float x, y, w, h; } PdRect;

/* ---- framebuffer rasterizer (pd_editor_draw.c) --------------------------- */

typedef struct { uint32_t *px; int w, h; float sx, sy; int raylib; } PdFB;

uint32_t pd_rgb(int r, int g, int b);
uint32_t pd_rgba(int r, int g, int b, int a);

void pd_fb_fill(PdFB *fb, PdRect r, uint32_t color);
void pd_fb_fill_round(PdFB *fb, PdRect r, float rad, uint32_t color);
void pd_fb_border_round(PdFB *fb, PdRect r, float rad, float width, uint32_t color);
void pd_fb_border(PdFB *fb, PdRect r, float width, uint32_t color);
void pd_fb_circle(PdFB *fb, float cx, float cy, float r, uint32_t color);
void pd_fb_ring(PdFB *fb, float cx, float cy, float r, float width, uint32_t color);
void pd_fb_sector(PdFB *fb, float cx, float cy, float r0, float r1, float a0, float a1, uint32_t color);
void pd_fb_line(PdFB *fb, float x1, float y1, float x2, float y2, float width, uint32_t color);
void pd_fb_fill_round_gradient(PdFB *fb, PdRect r, float rad, uint32_t top, uint32_t bottom);
void pd_fb_circle_gradient(PdFB *fb, float cx, float cy, float r, uint32_t top, uint32_t bottom);
/* Blit a 48x48 RGBA sprite cell (alpha-blended). */
void pd_fb_image(PdFB *fb, float x, float y, float w, float h, const unsigned char *rgba48);
/* Pad -> sprite cell: 0..15 kit, 16..111 percussion rows; GM notes use
   pd_editor_gm_sprite_index (0..47 for notes 35..81). */
int pd_editor_pad_sprite_index(int program, int pad);
int pd_editor_gm_sprite_index(int program, int note);

void pd_fb_blend_pixel(PdFB *fb, int x, int y, uint32_t color, float alpha);

/* Offscreen Raylib renderer lifecycle (src/gui/pd_raylib.c). Declared
   here without raylib.h so pd_editor.c can call them alongside
   <windows.h> on Windows. */
void pd_raylib_acquire(void);
void pd_raylib_release(void);
/* Knob grid geometry shared by draw (pd_editor_draw.c) and hit-testing
   (pd_editor.c) so the two cannot drift apart. A cell is the knob
   (diameter 2r) plus label+value underneath (30px); grid rows step
   cell_h + 6px clearance (room for the knob tick marks above). */
static inline float ed_knob_cell_h(float r) { return 2.0f * r + 30.0f; }
static inline float ed_knob_grid_step(float r) { return 2.0f * r + 36.0f; }
static inline void ed_knob_grid_pos(float gx, float gy, int cols, float cell_w, float r, int idx,
                                    float *cx, float *top)
{
    int col = idx % cols, row = idx / cols;
    *cx = gx + cell_w * 0.5f + (float)col * cell_w;
    *top = gy + (float)row * ed_knob_grid_step(r);
}

/* Physical Designer right-column scroll limit (content height minus the
   visible band between the column top and the actions row). Mirrors the
   compact no-scroll layout in pd_editor_draw.c: title 32 + dropdowns
   (32/row + 12 grid gap) + 4-column knob grid + derived tiles
   (34px rows, 6px gap) + Mix heading/description block (44px) + 12 gap
   + 1-row Mix knob grid. Total fits the band for every family. */
static inline int ed_phys_max_scroll(int fam)
{
    float step = ed_knob_grid_step(ED_PHYS_KNOB_R);
    int grid_rows = (fam == 3) ? 1 : 2;
    int derived_rows = (fam == 3) ? 1 : 2;
    int content = 32 + (fam == 3 ? 44 : 76) + (int)(grid_rows * step) +
                  (24 + derived_rows * 40 - 6) + (4 + 18 + 44 + 12) + (int)step;
    int band = ED_PD_H - 56 - 92;
    int mx = content - band;
    return mx > 0 ? mx : 0;
}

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
/* Imported preset library (session). Active index or -1. */
int  pd_editor_user_active(PdEditor *ed);
void pd_editor_user_apply(PdEditor *ed, int idx);
void pd_editor_user_remove(PdEditor *ed, int idx);
int pd_editor_inst_index_for_pad(PdEditor *ed, int pad);
/* Unified instrument registry (A-Z, deduped). */
int pd_editor_inst_count(void);
const char *pd_editor_inst_name(int idx);
const char *pd_editor_inst_category(int idx);   /* Drums/Cymbals/Metals/Percussion/Custom */
int pd_editor_inst_sprite(int idx);             /* sprite cell index or -1 */
int pd_editor_pad_inst(PdEditor *ed, int pad);  /* registry index for pad, -1 none */
/* User instrument lifecycle (fork-on-edit): returns the new registry
   index or -1. The slot is copied in; the entry lives in Custom. */
int pd_editor_inst_add_user(PdEditor *ed, const char *name, int category, const PDDesignSlot *slot);
int pd_editor_inst_id_of(int idx);              /* stable unique id, -1 invalid */
int pd_editor_inst_for_id(int id);              /* registry index or -1 */
void pd_editor_inst_touch(PdEditor *ed, int pad); /* mark pad diverged (fork on commit) */
/* Left-list helpers for the Physical Designer (registry by category). */
int pd_editor_inst_for_category(int cat, int nth);  /* nth-th registry index in cat, -1 none */
int pd_editor_inst_category_count(int cat);
/* position (0-based) of a registry index within its category, -1 none */
int pd_editor_inst_position_in_category(int idx);

#endif
