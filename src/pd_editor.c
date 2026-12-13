/*
 * pd_editor.c - editor state, hit-testing and input handling.
 * Layout mirrors the firmware editor (apps/physical-drummer editor):
 * header (name/category/programme), tabs (Presets/Pads/GM/Effects),
 * Drum Designer and Physical Designer as modal dialogs.
 * Drawing lives in pd_editor_draw.c.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pd_editor_internal.h"
#include "pd_phys_presets.h"
/* Note: gui/pd_raylib.h is deliberately not included here - raylib.h
   collides with <windows.h> (Rectangle/CloseWindow/ShowCursor). The
   acquire/release prototypes live in pd_editor_internal.h. */

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

/* ---- small helpers --------------------------------------------------------- */

static int ed_in_rect(float x, float y, float rx, float ry, float rw, float rh)
{
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

static float ed_clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void ed_copy(char *dst, int max, const char *src)
{
    int i = 0;
    if (max < 1) return;
    while (src && src[i] && i < max - 1) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

static int ed_len(const char *s) { int n = 0; while (s && s[n]) n++; return n; }


void pd_editor_set_status(PdEditor *ed, const char *msg)
{
    ed_copy(ed->status, (int)sizeof ed->status, msg ? msg : "");
    ed->status_ticks = 180;   /* ~6 s at 30 Hz */
}

float pd_editor_to_logical_x(PdEditor *ed, int px)
{
    if (ed->fb_w <= 0) return (float)px;
    return (float)px * (float)ED_W / (float)ed->fb_w;
}

float pd_editor_to_logical_y(PdEditor *ed, int py)
{
    if (ed->fb_h <= 0) return (float)py;
    return (float)py * (float)ED_H / (float)ed->fb_h;
}

const PdParamDef *pd_editor_param(int id)
{
    if (id < 0 || id >= PD_PAR_COUNT) return NULL;
    return &pd_param_defs()[id];
}

static void ed_host_set(PdEditor *ed, int id, float v)
{
    if (ed->host.set_param) ed->host.set_param(ed->host.ud, id, v);
}

void pd_editor_sync_params(PdEditor *ed)
{
    PDPatch cap;
    pd_instance_get_params(ed->inst, ed->params);
    if (pd_instance_capture_patch(ed->inst, &cap) == 0) ed->patch = cap;
}

/* ---- parameters / program ---------------------------------------------------- */

/* Grab/release OS keyboard focus via the backend (no-op if unset). */
static void ed_grab_kbd(PdEditor *ed, int grab)
{
    if (ed->host.grab_keyboard) ed->host.grab_keyboard(ed->host.ud, grab);
}

/* Set the text-focus field and grab/release keyboard focus to match.
   Grab on EVERY entry into a text field, even field-to-field or while
   already focused: hosts (Reason especially) happily steal OS focus
   back after a click, and a second click must re-grab or typing is
   dead while the editor still believes it is focused. */
static void ed_set_focus(PdEditor *ed, int focus)
{
    int was = ed->focus;
    ed->focus = focus;
    if (focus != TF_NONE) ed_grab_kbd(ed, 1);
    else if (was != TF_NONE) ed_grab_kbd(ed, 0);
}

static void ed_user_capture(PdEditor *ed);   /* defined with the library below */

/* Instrument categories (registry order). */
enum { ICAT_DRUMS = 0, ICAT_CYMBALS, ICAT_METALS, ICAT_PERCUSSION, ICAT_CUSTOM, ICAT_COUNT };

void pd_editor_set_program(PdEditor *ed, int prog)
{
    int old_prog, pad;
    if (prog < 0) prog = 0;
    if (prog >= pd_engine_program_count()) prog = pd_engine_program_count() - 1;
    ed->kb_pad = -1;
    if (ed->user_active >= 0 && ed->user_active < ed->user_count)
        ed_user_capture(ed);   /* switching to factory keeps user edits */
    ed->user_active = -1;
    for (pad = 0; pad < 16; pad++) ed->pad_inst[pad] = -1;   /* factory identities re-derive */
    /* Factory pads must be pure factory: wipe every designed slot
       (apply_patch will restore the blue preset's slots on demand). */
    {
        int pad;
        PDDesignSlot empty;
        memset(&empty, 0, sizeof empty);
        for (pad = 0; pad < 16; pad++)
            pd_instance_design_set_slot(ed->inst, prog, pad, &empty);
    }
    memset(ed->phys_name, 0, sizeof ed->phys_name);   /* provenance is per-program */
    ed->phys_draft_valid = 0;
    old_prog = (int)ed->params[PD_PAR_PROGRAM];
    ed_host_set(ed, PD_PAR_PROGRAM, (float)prog);
    ed_host_set(ed, PD_PAR_DZ_PROG, (float)prog);
    pd_editor_sync_params(ed);
    /* Firmware setProgram(): switching programme adopts the new
       programme's factory name in the field (and clears any pending
       edit buffer), so the field never sticks on the previous name.
       (Check old_prog BEFORE sync overwrites patch.program.) */
    if (ed->focus != TF_PATCHNAME || old_prog != prog)
    {
        ed_copy(ed->patch_name_buf, (int)sizeof ed->patch_name_buf, pd_engine_program_name(prog));
        pd_instance_set_patch_name(ed->inst, ed->patch_name_buf);
        pd_editor_sync_params(ed);
    }
    pd_editor_load_pad(ed, ed->sel_pad);
}

/* ---- designer slot --------------------------------------------------------------- */

void pd_editor_load_pad(PdEditor *ed, int pad)
{
    int prog = (int)ed->params[PD_PAR_PROGRAM];
    PDDesignSlot ds;
    ed->pending_inst = -1;   /* a staged pick applies to the pad it was chosen on */
    ed->sel_pad = pad;
    ed->phys_draft_valid = 0;
    ed->phys_draft_name[0] = 0;
    memset(&ds, 0, sizeof ds);
    ed->cur_designed = pd_instance_design_get_slot(ed->inst, prog, pad, &ds);
    if (ed->cur_designed)
    {
        ed->cur = ds;
    }
    else
    {
        /* Firmware current(): factoryFor(pad) keeps the factory
           instrument's real kind/values in the working copy, so the
           Drum Designer shows e.g. "Snare" (not "Factory sound") for
           an undesigned snare pad. cur_designed stays 0. */
        PDDesignSlot fs;
        memset(&fs, 0, sizeof fs);
        if (pd_engine_factory_pad(prog, pad, &fs)) ed->cur = fs;
        else { ed->cur = ds; ed->cur.kind = 0; }
    }
    /* The pad title field (one buffer, TF_PADTITLE) always shows the
       stored custom title of the selected pad, empty when unset. */
    if (ed->focus != TF_PADTITLE)
    {
        ed_copy(ed->pad_title_buf, (int)sizeof ed->pad_title_buf, ed->patch.padNames[pad]);
        ed_copy(ed->pad_name_buf, (int)sizeof ed->pad_name_buf, ed->patch.padNames[pad]);
    }
}

void pd_editor_push_cur(PdEditor *ed)
{
    int prog = (int)ed->params[PD_PAR_PROGRAM];
    /* committing a designer draft promotes its instrument identity */
    if (ed->phys_draft_valid && ed->phys_draft_name[0])
        ed_copy(ed->phys_name[ed->sel_pad], (int)sizeof ed->phys_name[ed->sel_pad], ed->phys_draft_name);
    if (ed->phys_draft_inst >= 0)
    {
        ed->pad_inst[ed->sel_pad] = ed->phys_draft_inst;
        ed->phys_draft_inst = -1;
    }
    /* Value tweaks (knobs/fields) change sound/config in place and keep
       the pad's instrument name/image (firmware behaviour). Forking and
       renaming here made every knob turn append "(custom)" without
       audibly changing the design, so it has been removed. */
    pd_instance_design_set_slot(ed->inst, prog, ed->sel_pad, &ed->cur);
    ed->cur_designed = ed->cur.kind != 0;
    ed_host_set(ed, PD_PAR_DZ_PROG, (float)prog);
    ed_host_set(ed, PD_PAR_DZ_PAD, (float)ed->sel_pad);
    ed_host_set(ed, PD_PAR_DZ_KIND, (float)ed->cur.kind);
    ed_host_set(ed, PD_PAR_DZ_FREQ, ed->cur.freq);
    ed_host_set(ed, PD_PAR_DZ_P1, ed->cur.p1);
    ed_host_set(ed, PD_PAR_DZ_P2, ed->cur.p2);
    ed_host_set(ed, PD_PAR_DZ_PAN, ed->cur.pan);
    ed_host_set(ed, PD_PAR_DZ_LEVEL, ed->cur.gain > 0 ? ed->cur.gain : 1.0f);
    ed_host_set(ed, PD_PAR_DZ_ENS, ed->cur.ens);
    ed_host_set(ed, PD_PAR_DZ_W, ed->cur.geo.width);
    ed_host_set(ed, PD_PAR_DZ_H, ed->cur.geo.height);
    ed_host_set(ed, PD_PAR_DZ_D, ed->cur.geo.depth);
    ed_host_set(ed, PD_PAR_DZ_WALL, ed->cur.geo.wallThickness);
    ed_host_set(ed, PD_PAR_DZ_TENSION, ed->cur.geo.tension);
    ed_host_set(ed, PD_PAR_DZ_DAMP, ed->cur.geo.damping);
    ed_host_set(ed, PD_PAR_DZ_STRIKE, ed->cur.geo.strikePos);
    ed_host_set(ed, PD_PAR_DZ_MATERIAL, (float)ed->cur.geo.material);
    ed_host_set(ed, PD_PAR_DZ_SHAPE, (float)ed->cur.geo.shape);
    ed_host_set(ed, PD_PAR_DZ_WIRES, ed->cur.geo.wires);
    ed_host_set(ed, PD_PAR_DZ_CYM_PROFILE, (float)ed->cur.cym.profile);
    ed_host_set(ed, PD_PAR_DZ_CYM_MATERIAL, (float)ed->cur.cym.material);
    ed_host_set(ed, PD_PAR_DZ_CYM_DIAM, ed->cur.cym.diameter);
    ed_host_set(ed, PD_PAR_DZ_CYM_THICK, ed->cur.cym.thickness);
    ed_host_set(ed, PD_PAR_DZ_CYM_BELL, ed->cur.cym.bell);
    ed_host_set(ed, PD_PAR_DZ_CYM_WASH, ed->cur.cym.wash);
    ed_host_set(ed, PD_PAR_DZ_CYM_STRIKE, ed->cur.cym.strike);
    pd_editor_sync_params(ed);
}

int pd_editor_pad_is_edited(PdEditor *ed, int pad)
{
    return ed->patch.slots[pad].kind != 0;
}

/* normalized distances for nearest-physical-preset name matching */
static float ed_geo_dist(const PDGeometry *a, const PDGeometry *b)
{
    float dw = (a->width - b->width) / 30.0f;
    float dh = (a->height - b->height) / 30.0f;
    float dd = (a->depth - b->depth) / 30.0f;
    float dwl = (a->wallThickness - b->wallThickness) / 8.0f;
    float dt = a->tension - b->tension, dn = a->damping - b->damping;
    float ds = a->strikePos - b->strikePos, dwi = a->wires - b->wires;
    float s = dw * dw + dh * dh + dd * dd + dwl * dwl
            + 0.09f * (dt * dt + dn * dn + ds * ds + dwi * dwi);   /* tweaks are minor */
    if (a->shape != b->shape) s += 10.0f;
    if (a->material != b->material) s += 10.0f;
    return s;
}

static float ed_cym_dist(const PDCymGeometry *a, const PDCymGeometry *b)
{
    float dd = (a->diameter - b->diameter) / 45.0f;
    float dt = (a->thickness - b->thickness) / 1.5f;
    float db = a->bell - b->bell, dw = a->wash - b->wash, ds = a->strike - b->strike;
    float s = dd * dd + dt * dt + 0.09f * (db * db + dw * dw + ds * ds);
    if (a->profile != b->profile) s += 10.0f;
    if (a->material != b->material) s += 10.0f;
    return s;
}

/* name shown on the pad grid: custom title, else the pad's instrument
   (registry identity), else GM/preset match, else kind */
const char *pd_editor_pad_display_name(PdEditor *ed, int pad)
{
    static char buf[64];
    int prog = (int)ed->params[PD_PAR_PROGRAM];
    const char *custom = ed->patch.padNames[pad];
    if (custom && custom[0]) return custom;
    if (ed->pad_inst[pad] >= 0)
    {
        const char *nm = pd_editor_inst_name(ed->pad_inst[pad]);
        if (nm && nm[0]) return nm;
    }
    /* match a designed slot against factory pads, then GM, then preset names */
    if (ed->patch.slots[pad].kind)
    {
        int p, n;
        PDDesignSlot want;
        memset(&want, 0, sizeof want);
        want.kind = ed->patch.slots[pad].kind;
        want.freq = ed->patch.slots[pad].freq;
        want.p1 = ed->patch.slots[pad].p1;
        want.p2 = ed->patch.slots[pad].p2;
        want.pan = ed->patch.slots[pad].pan;
        want.gain = ed->patch.slots[pad].gain;
        want.geo = ed->patch.geo[pad];
        want.cym = ed->patch.cym[pad];
        want.ens = ed->patch.ens[pad];
        /* Committed physical provenance (firmware physName(d.phys)):
           designer tweaks to a kind16/17 design keep its preset name. */
        if ((want.kind == 16 || want.kind == 17) && ed->phys_name[pad][0])
            return ed->phys_name[pad];
        for (p = 0; p < pd_engine_program_count(); p++)
        {
            if (!pd_engine_is_pad_program(p)) continue;
            for (n = 0; n < 16; n++)
            {
                PDDesignSlot fs;
                memset(&fs, 0, sizeof fs);
                if (!pd_engine_factory_pad(p, n, &fs)) continue;
                if (fs.kind == want.kind && fs.freq == want.freq && fs.p1 == want.p1 &&
                    fs.p2 == want.p2 && fs.pan == want.pan)
                {
                    ed_copy(buf, (int)sizeof buf, pd_engine_factory_pad_name(p, n));
                    return buf;
                }
            }
        }
        for (n = 35; n <= 81; n++)
        {
            PDDesignSlot gm;
            memset(&gm, 0, sizeof gm);
            if (!pd_engine_gm_instrument(n, &gm)) continue;
            if (gm.kind == want.kind && gm.freq == want.freq && gm.p1 == want.p1 &&
                gm.p2 == want.p2 && gm.pan == want.pan)
            {
                ed_copy(buf, (int)sizeof buf, pd_engine_gm_name(n));
                return buf;
            }
        }
        /* Physical preset by nearest geometry/cymbal (firmware keeps
           the preset name via its stored phys id, so tweaking a value
           in the designer must not rename the pad to "Geometry drum";
           nearest-preset is the slot-only equivalent). */
        if (want.kind == 16)
        {
            float best = 1e30f; const char *nm = NULL; int i;
            for (i = 0; i < PD_DRUM_ITEM_COUNT + PD_METAL_ITEM_COUNT; i++)
            {
                const PDGeometry *g = i < PD_DRUM_ITEM_COUNT ? &PD_DRUM_ITEMS[i].geo
                                          : &PD_METAL_ITEMS[i - PD_DRUM_ITEM_COUNT].geo;
                float d = ed_geo_dist(&want.geo, g);
                if (d < best) { best = d; nm = i < PD_DRUM_ITEM_COUNT ? PD_DRUM_ITEMS[i].name : PD_METAL_ITEMS[i - PD_DRUM_ITEM_COUNT].name; }
            }
            if (nm)
            {
                /* freeze provenance so later tweaks cannot rename it */
                if (!ed->phys_name[pad][0]) ed_copy(ed->phys_name[pad], (int)sizeof ed->phys_name[pad], nm);
                return ed->phys_name[pad];
            }
        }
        if (want.kind == 17)
        {
            float best = 1e30f; const char *nm = NULL; int i;
            for (i = 0; i < PD_CYM_ITEM_COUNT; i++)
            {
                float d = ed_cym_dist(&want.cym, &PD_CYM_ITEMS[i].cym);
                if (d < best) { best = d; nm = PD_CYM_ITEMS[i].name; }
            }
            if (nm)
            {
                if (!ed->phys_name[pad][0]) ed_copy(ed->phys_name[pad], (int)sizeof ed->phys_name[pad], nm);
                return ed->phys_name[pad];
            }
        }
        /* Simple kinds: value tweaks (freq/p1/p2/...) on a pad of the
           same kind keep the factory name; only a kind change renames
           (to the kind name, until it matches a known instrument). */
        {
            PDDesignSlot fs;
            memset(&fs, 0, sizeof fs);
            if (pd_engine_factory_pad(prog, pad, &fs) && fs.kind == want.kind)
                return pd_engine_factory_pad_name(prog, pad);
        }
        return pd_engine_kind_name(want.kind);
    }
    return pd_engine_factory_pad_name(prog, pad);
}

/* ---- kind field specs (mirror editor KINDS) --------------------------------------- */

static const KindSpec KIND_SPECS[18] =
{
    { "Factory instrument", "", 0, 0, "", 0, 0, 0, "", 0, 0, 0,
      "Factory pad sound. Adjust a control to make your own design." },
    { "Kick", "Pitch", 30, 200, "Pitch sweep", 0, 6, 1, "Decay", .1f, 1.5f, 1,
      "Kick: freq base Hz, P1 pitch sweep, P2 decay s." },
    { "Snare", "Tone", 100, 400, "", 0, 0, 0, "Decay", .08f, .8f, 1,
      "Snare: freq body Hz, P2 decay s." },
    { "Clap", "", 0, 0, "", 0, 0, 0, "", 0, 0, 0,
      "Hand clap: three bursts and a tail." },
    { "Hi-hat closed", "", 0, 0, "", 0, 0, 0, "", 0, 0, 0,
      "Closed hi-hat." },
    { "Hi-hat open", "", 0, 0, "", 0, 0, 0, "", 0, 0, 0,
      "Open hi-hat." },
    { "Cymbal", "", 0, 0, "Cymbal", 0, 5, 2, "", 0, 0, 0,
      "Cymbal: P1 cymbal type (closed/open/crash/ride/splash/china)." },
    { "Drum skin (Karplus)", "Pitch", 60, 800, "Ring", .05f, 1.5f, 1, "Brightness", 0, 1, 1,
      "Drum skin: P1 ring time s, P2 brightness." },
    { "Wood (Karplus)", "Pitch", 200, 4000, "Ring", .03f, .6f, 1, "Brightness", 0, 1, 1,
      "Wood: P1 ring time s, P2 brightness." },
    { "Metal / bar (modal)", "Pitch", 100, 6000, "Material", 0, 14, 2, "Decay x (0 = normal)", 0, 3, 1,
      "Metal/bar: P1 modal preset, P2 decay x (0 = 1)." },
    { "Shaker", "Centre", 2000, 12000, "Decay", .05f, 1, 1, "Level", .1f, 1.5f, 1,
      "Shaker: freq centre Hz, P1 decay s, P2 level." },
    { "Bar (keyboard)", "", 0, 0, "", 0, 0, 0, "", 0, 0, 0,
      "Keyboard bar: pitch follows the note played." },
    { "Membrane drum", "Pitch", 60, 800, "Ring", .1f, 1.2f, 1, "Type", 0, 11, 2,
      "Membrane: P1 decay s, P2 membrane variant." },
    { "Guiro", "Centre", 2000, 8000, "Ticks", 1, 24, 1, "Tick gap", .005f, .05f, 1,
      "Guiro: freq band Hz, P1 ticks, P2 tick period s." },
    { "Whistle", "Pitch", 1500, 4000, "Length", .05f, 1, 1, "", 0, 0, 0,
      "Whistle: freq Hz, P1 length s." },
    { "Cuica", "Pitch", 200, 600, "Length", .1f, 1, 1, "Type", 0, 1, 2,
      "Cuica: freq Hz, P1 length s, P2 mute/open." },
    { "Geometry drum (physical model)", "", 0, 0, "", 0, 0, 0, "", 0, 0, 0,
      "Geometry drum: size, tension, damping and material decide the sound." },
    { "Physical cymbal (physical model)", "", 0, 0, "", 0, 0, 0, "", 0, 0, 0,
      "Physical cymbal: diameter, alloy, bell and wash decide the sound." },
};

const KindSpec *pd_editor_kind_spec(int kind)
{
    if (kind < 0 || kind > 17) kind = 12;
    return &KIND_SPECS[kind];
}

static const char *const MEMB_NAMES[12] =
{
    "Conga open", "Conga slap", "Conga mute", "Bongo", "Tom", "Cajon bass",
    "Cajon slap", "Cajon tap", "Timbale", "Timbale rim", "Timpani", "Frame drum"
};

int pd_editor_kind_dd_count(int kind, int which)
{
    const KindSpec *ks = pd_editor_kind_spec(kind);
    int mode = which == 1 ? ks->p1mode : ks->p2mode;
    if (mode != 2) return 0;
    if (kind == 9 && which == 1) return pd_engine_modal_preset_count();
    if (kind == 6 && which == 1) return pd_engine_cym_profile_count();
    if (kind == 12 && which == 2) return 12;
    if (kind == 15 && which == 2) return 2;
    return 0;
}

const char *pd_editor_kind_dd_name(int kind, int which, int idx)
{
    if (kind == 9 && which == 1) return pd_engine_modal_preset_name(idx);
    if (kind == 6 && which == 1) return pd_engine_cym_profile_name(idx);
    if (kind == 12 && which == 2) return (idx >= 0 && idx < 12) ? MEMB_NAMES[idx] : "";
    if (kind == 15 && which == 2) return idx ? "Open" : "Muted";
    return "";
}

float pd_editor_kind_dd_value(int kind, int which, int idx)
{
    (void)kind; (void)which;
    return (float)idx;
}

/* ---- designer fields --------------------------------------------------------------- */

float pd_editor_field_get(PdEditor *ed, int field)
{
    switch (field)
    {
    case DF_FREQ: return ed->cur.freq;
    case DF_P1: return ed->cur.p1;
    case DF_P2: return ed->cur.p2;
    case DF_PAN: return ed->cur.pan;
    case DF_LEVEL: return ed->cur.gain;
    case DF_ENS: return ed->cur.ens;
    case DF_GW: return ed->cur.geo.width;
    case DF_GH: return ed->cur.geo.height;
    case DF_GD: return ed->cur.geo.depth;
    case DF_WALL: return ed->cur.geo.wallThickness;
    case DF_TENSION: return ed->cur.geo.tension;
    case DF_DAMP: return ed->cur.geo.damping;
    case DF_STRIKE: return ed->cur.geo.strikePos;
    case DF_WIRES: return ed->cur.geo.wires;
    case DF_CYMDIAM: return ed->cur.cym.diameter;
    case DF_CYMTHICK: return ed->cur.cym.thickness;
    case DF_CYMBELL: return ed->cur.cym.bell;
    case DF_CYMWASH: return ed->cur.cym.wash;
    case DF_CYMSTRIKE: return ed->cur.cym.strike;
    case DF_PERCSIZE: return ed->phys_perc_size;
    case DF_PERCDAMP: return ed->phys_perc_damp;
    case DF_PERCSTRIKE: return ed->phys_perc_strike;
    default: return 0.0f;
    }
}

const char *pd_editor_field_label(int field)
{
    const KindSpec *ks;
    switch (field)
    {
    case DF_FREQ: return "Freq";
    case DF_PAN: return "Pan";
    case DF_LEVEL: return "Level";
    case DF_ENS: return "Ensemble";
    case DF_GW: return "Width";
    case DF_GH: return "Height";
    case DF_GD: return "Depth";
    case DF_WALL: return "Wall thickness";
    case DF_TENSION: return "Tension";
    case DF_DAMP: return "Damping";
    case DF_STRIKE: return "Strike position";
    case DF_WIRES: return "Snare wires";
    case DF_CYMDIAM: return "Diameter";
    case DF_CYMTHICK: return "Thickness";
    case DF_CYMBELL: return "Bell size";
    case DF_CYMWASH: return "Wash";
    case DF_CYMSTRIKE: return "Strike point";
    case DF_PERCSIZE: return "Size";
    case DF_PERCDAMP: return "Damping";
    case DF_PERCSTRIKE: return "Strike";
    default: break;
    }
    (void)ks;
    return "";
}

/* label used by the dialogs (kind-aware for freq/p1/p2) */
static const char *ed_dlg_field_label(PdEditor *ed, int field)
{
    const KindSpec *ks = pd_editor_kind_spec(ed->cur.kind);
    if (field == DF_FREQ) return ks->freq_label[0] ? ks->freq_label : "Freq";
    if (field == DF_P1) return ks->p1_label[0] ? ks->p1_label : "P1";
    if (field == DF_P2) return ks->p2_label[0] ? ks->p2_label : "P2";
    return pd_editor_field_label(field);
}

void pd_editor_field_range(PdEditor *ed, int field, float *mn, float *mx)
{
    const KindSpec *ks = pd_editor_kind_spec(ed->cur.kind);
    *mn = 0; *mx = 1;
    switch (field)
    {
    case DF_FREQ: *mn = ks->fmin; *mx = ks->fmax; break;
    case DF_P1: *mn = ks->p1min; *mx = ks->p1max; break;
    case DF_P2: *mn = ks->p2min; *mx = ks->p2max; break;
    case DF_PAN: *mn = -1; *mx = 1; break;
    case DF_LEVEL: *mn = 0.05f; *mx = 2; break;
    case DF_ENS: *mn = 0; *mx = 1; break;
    case DF_GW: case DF_GH: case DF_GD: *mn = 1; *mx = 200; break;
    case DF_WALL: *mn = 0; *mx = 30; break;
    case DF_TENSION: case DF_DAMP: case DF_STRIKE: case DF_WIRES: *mn = 0; *mx = 1; break;
    case DF_CYMDIAM: *mn = 10; *mx = 80; break;
    case DF_CYMTHICK: *mn = 0.3f; *mx = 4; break;
    case DF_CYMBELL: case DF_CYMWASH: case DF_CYMSTRIKE: *mn = 0; *mx = 1; break;
    case DF_PERCSIZE: *mn = 2; *mx = 80; break;
    case DF_PERCDAMP: case DF_PERCSTRIKE: *mn = 0; *mx = 1; break;
    default: break;
    }
}

static float ed_field_default(int field)
{
    switch (field)
    {
    case DF_FREQ: return 440.0f;
    case DF_P1: return 0.5f;
    case DF_P2: return 0.0f;
    case DF_PAN: return 0.0f;
    case DF_LEVEL: return 1.0f;
    case DF_ENS: return 0.0f;
    case DF_GW: return 35.0f;
    case DF_GH: return 30.0f;
    case DF_GD: return 28.0f;
    case DF_WALL: return 8.0f;
    case DF_TENSION: return 0.6f;
    case DF_DAMP: return 0.4f;
    case DF_STRIKE: return 0.5f;
    case DF_WIRES: return 0.2f;
    case DF_CYMDIAM: return 42.0f;
    case DF_CYMTHICK: return 1.2f;
    case DF_CYMBELL: return 0.4f;
    case DF_CYMWASH: return 0.5f;
    case DF_CYMSTRIKE: return 0.6f;
    case DF_PERCSIZE: return 20.0f;
    case DF_PERCDAMP: return 0.5f;
    case DF_PERCSTRIKE: return 0.6f;
    default: return 0.0f;
    }
}

static void ed_phys_recompute_perc(PdEditor *ed);

static void ed_phys_apply_item_ex(PdEditor *ed, int commit);

void pd_editor_field_set(PdEditor *ed, int field, float v)
{
    float mn, mx;
    pd_editor_field_range(ed, field, &mn, &mx);
    v = ed_clampf(v, mn, mx);
    if (!ed->cur_designed && ed->cur.kind == 0)
    {
        int prog = (int)ed->params[PD_PAR_PROGRAM];
        PDDesignSlot fs;
        memset(&fs, 0, sizeof fs);
        if (pd_engine_factory_pad(prog, ed->sel_pad, &fs) && fs.kind)
            ed->cur.kind = fs.kind;
    }
    /* Geometry/cymbal knobs only sound when the pad IS a geometry /
       cymbal design. Tweaking one on a factory pad (e.g. a Snare, kind
       2) must promote the pad: if the drafted instrument is already
       physical apply it as a draft, otherwise seed kind 16/17 from the
       geometric defaults, then apply this field value. */
    if (field >= DF_GW && field <= DF_WIRES && ed->cur.kind != 16)
    {
        int drafted = 0;
        if (ed->phys_registry >= 0)
        {
            ed_phys_apply_item_ex(ed, 0);
            drafted = (ed->cur.kind == 16);
        }
        if (!drafted)
        {
            ed->cur.kind = 16;
            ed->cur.geo = PD_GEO_PRESETS[1].geo;
        }
    }
    else if (field >= DF_CYMDIAM && field <= DF_CYMSTRIKE && ed->cur.kind != 17)
    {
        int drafted = 0;
        if (ed->phys_registry >= 0)
        {
            ed_phys_apply_item_ex(ed, 0);
            drafted = (ed->cur.kind == 17);
        }
        if (!drafted)
        {
            ed->cur.kind = 17;
            ed->cur.cym.profile = CYMBAL_PROFILE_CRASH;
            ed->cur.cym.material = CYM_MAT_B20;
            ed->cur.cym.diameter = 42; ed->cur.cym.thickness = 1.2f;
            ed->cur.cym.bell = 0.5f; ed->cur.cym.wash = 0.5f; ed->cur.cym.strike = 0.5f;
        }
    }
    switch (field)
    {
    case DF_FREQ: ed->cur.freq = v; break;
    case DF_P1: ed->cur.p1 = v; break;
    case DF_P2: ed->cur.p2 = v; break;
    case DF_PAN: ed->cur.pan = v; break;
    case DF_LEVEL: ed->cur.gain = v; break;
    case DF_ENS: ed->cur.ens = v; break;
    case DF_GW: ed->cur.geo.width = v; break;
    case DF_GH: ed->cur.geo.height = v; break;
    case DF_GD: ed->cur.geo.depth = v; break;
    case DF_WALL: ed->cur.geo.wallThickness = v; break;
    case DF_TENSION: ed->cur.geo.tension = v; break;
    case DF_DAMP: ed->cur.geo.damping = v; break;
    case DF_STRIKE: ed->cur.geo.strikePos = v; break;
    case DF_WIRES: ed->cur.geo.wires = v; break;
    case DF_CYMDIAM: ed->cur.cym.diameter = v; break;
    case DF_CYMTHICK: ed->cur.cym.thickness = v; break;
    case DF_CYMBELL: ed->cur.cym.bell = v; break;
    case DF_CYMWASH: ed->cur.cym.wash = v; break;
    case DF_CYMSTRIKE: ed->cur.cym.strike = v; break;
    case DF_PERCSIZE:
        ed->phys_perc_size = v;
        ed_phys_recompute_perc(ed);
        return;
    case DF_PERCDAMP:
        ed->phys_perc_damp = v;
        ed_phys_recompute_perc(ed);
        return;
    case DF_PERCSTRIKE:
        ed->phys_perc_strike = v;
        ed_phys_recompute_perc(ed);
        return;
    default: break;
    }
    pd_editor_push_cur(ed);
}

/* ---- lifecycle --------------------------------------------------------------------- */

PdEditor *pd_editor_create(PdInstance *inst, const PdEditorHost *host)
{
    PdEditor *ed = (PdEditor *)calloc(1, sizeof *ed);
    const char *home;
    if (!ed) return NULL;
    pd_raylib_acquire();   /* refcount the offscreen GL context (see gui/pd_raylib.c) */
    ed->inst = inst;
    if (host) ed->host = *host;
    ed->fb_w = ED_W;
    ed->fb_h = ED_H;
    ed->sel_pad = 0;
    ed->pressed_pad = -1;
    ed->kb_pad = -1;
    ed->tab = TAB_PADS;
    pd_editor_sync_params(ed);
    ed_copy(ed->patch_name_buf, (int)sizeof ed->patch_name_buf, ed->patch.name);
    pd_editor_load_pad(ed, 0);
    home = getenv("HOME");
    if (!home || !home[0]) home = getenv("USERPROFILE");
    ed_copy(ed->fb_dir, (int)sizeof ed->fb_dir, home && home[0] ? home : ".");
    ed->midi_seen = pd_instance_noteon_count(inst);
    ed->user_cap = 0;
    ed->user_count = 0;
    ed->user_active = -1;
    ed->pending_inst = -1;
    ed->phys_registry = -1;
    {
        int pi;
        for (pi = 0; pi < 16; pi++) ed->pad_inst[pi] = -1;
        ed->phys_draft_inst = -1;
    }
    return ed;
}

void pd_editor_destroy(PdEditor *ed)
{
    if (!ed) return;
    free(ed->fb_entries);
    free(ed->user_presets);
    free(ed);
    pd_raylib_release();
}

void pd_editor_resize(PdEditor *ed, int fb_width, int fb_height)
{
    if (!ed) return;
    if (fb_width > 0) ed->fb_w = fb_width;
    if (fb_height > 0) ed->fb_h = fb_height;
}

void pd_editor_refresh(PdEditor *ed)
{
    if (!ed) return;
    memset(ed->phys_name, 0, sizeof ed->phys_name);   /* patch replaced: re-derive */
    ed->phys_draft_valid = 0;
    pd_editor_sync_params(ed);
    if (ed->focus != TF_PATCHNAME)
        ed_copy(ed->patch_name_buf, (int)sizeof ed->patch_name_buf, ed->patch.name);
    pd_editor_load_pad(ed, ed->sel_pad);
    /* a fresh patch/preset load: identities re-derive from slots */
    {
        int pi;
        for (pi = 0; pi < 16; pi++)
        {
            ed->pad_inst[pi] = -1;
            ed->pad_inst_dirty[pi] = 0;
            (void)pd_editor_pad_inst(ed, pi);
        }
    }
}

/* ---- imported preset library (session) ------------------------------------------ */

static void ed_user_capture(PdEditor *ed)
{
    PDPatch cur;
    if (!ed || ed->user_active < 0 || ed->user_active >= ed->user_count) return;
    if (pd_instance_capture_patch(ed->inst, &cur) == 0)
        ed->user_presets[ed->user_active] = cur;
}

static int ed_user_add(PdEditor *ed, const PDPatch *p)
{
    int idx;
    if (!ed || !p) return -1;
    if (ed->user_count >= ed->user_cap)
    {
        int nc = ed->user_cap ? ed->user_cap * 2 : 8;
        PDPatch *np = (PDPatch *)realloc(ed->user_presets, sizeof(PDPatch) * (size_t)nc);
        if (!np) return -1;
        ed->user_presets = np;
        ed->user_cap = nc;
    }
    idx = ed->user_count++;
    ed->user_presets[idx] = *p;
    return idx;
}

int pd_editor_user_active(PdEditor *ed)
{
    return ed ? ed->user_active : -1;
}

void pd_editor_user_apply(PdEditor *ed, int idx)
{
    if (!ed || idx < 0 || idx >= ed->user_count) return;
    ed_user_capture(ed);        /* keep edits to the currently active preset */
    ed->user_active = idx;
    pd_instance_apply_patch(ed->inst, &ed->user_presets[idx]);
    pd_editor_refresh(ed);
    memset(ed->phys_name, 0, sizeof ed->phys_name);
    ed->phys_draft_valid = 0;
    pd_editor_load_pad(ed, ed->sel_pad);
    pd_editor_sync_params(ed);
    if (ed->focus != TF_PATCHNAME)
        ed_copy(ed->patch_name_buf, (int)sizeof ed->patch_name_buf, ed->patch.name);
}

void pd_editor_user_remove(PdEditor *ed, int idx)
{
    char msg[96];
    if (!ed || idx < 0 || idx >= ed->user_count) return;
    snprintf(msg, sizeof msg, "Removed %s", ed->user_presets[idx].name);
    if (idx < ed->user_active) ed->user_active--;
    else if (idx == ed->user_active) ed->user_active = -1;
    if (idx < ed->user_count - 1)
        memmove(&ed->user_presets[idx], &ed->user_presets[idx + 1],
                sizeof(PDPatch) * (size_t)(ed->user_count - idx - 1));
    ed->user_count--;
    pd_editor_set_status(ed, msg);
    pd_editor_sync_params(ed);
}

/* ---- text fields --------------------------------------------------------------------- */

static char *ed_focus_buf(PdEditor *ed, int *max)
{
    switch (ed->focus)
    {
    case TF_PATCHNAME: *max = (int)sizeof ed->patch_name_buf; return ed->patch_name_buf;
    case TF_PADNAME: case TF_PADTITLE: *max = (int)sizeof ed->pad_title_buf; return ed->pad_title_buf;
    case TF_COPYNAME: *max = (int)sizeof ed->copy_name_buf; return ed->copy_name_buf;
    case TF_FBDIR: *max = (int)sizeof ed->fb_dir; return ed->fb_dir;
    case TF_FBFNAME: *max = (int)sizeof ed->fb_name; return ed->fb_name;
    default: *max = 0; return NULL;
    }
}

static void ed_commit_text(PdEditor *ed)
{
    if (ed->focus == TF_PATCHNAME)
    {
        pd_instance_set_patch_name(ed->inst, ed->patch_name_buf);
        ed_user_capture(ed);   /* renamed preset keeps its new name on switch */
    }
    else if (ed->focus == TF_PADNAME || ed->focus == TF_PADTITLE)
    {
        /* Firmware commit(): the field holds only the custom title
           (derived name is a draw placeholder, never in the buffer),
           so write it verbatim — "" clears. Designer value edits never
           pass through here and never touch the pad name. */
        pd_instance_set_pad_name(ed->inst, ed->sel_pad, ed->pad_title_buf);
    }
    /* TF_COPYNAME is committed by the copy dialog's button handler */
}

static void ed_blur(PdEditor *ed)
{
    ed_commit_text(ed);
    ed_set_focus(ed, TF_NONE);
    pd_editor_sync_params(ed);
    ed_copy(ed->pad_name_buf, (int)sizeof ed->pad_name_buf, ed->patch.padNames[ed->sel_pad]);
    ed_copy(ed->pad_title_buf, (int)sizeof ed->pad_title_buf, ed->patch.padNames[ed->sel_pad]);
}

/* ---- file browser (unchanged core) ----------------------------------------------------- */

static void ed_fb_rebuild(PdEditor *ed)
{
    ed->fb_count = 0;
    ed->fb_scroll = 0;
    ed->fb_sel = -1;
    if (ed->fb_cap < 1)
    {
        ed->fb_entries = (PdDirEntry *)realloc(ed->fb_entries, sizeof(PdDirEntry) * 64);
        if (ed->fb_entries) ed->fb_cap = 64;
    }
    if (ed->fb_entries && ed->fb_cap >= 1)
    {
        ed_copy(ed->fb_entries[0].name, 256, "..");
        ed->fb_entries[0].is_dir = 1;
        ed->fb_count = 1;
    }
#ifdef _WIN32
    {
        char pattern[600];
        WIN32_FIND_DATAA fd;
        HANDLE h;
        snprintf(pattern, sizeof pattern, "%s\\*.*", ed->fb_dir);
        h = FindFirstFileA(pattern, &fd);
        if (h != INVALID_HANDLE_VALUE)
        {
            do
            {
                const char *nm = fd.cFileName;
                int is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                size_t nl;
                if (strcmp(nm, ".") == 0 || strcmp(nm, "..") == 0) continue;
                nl = strlen(nm);
                if (!is_dir)
                {
                    if (nl < 3 || _stricmp(nm + nl - 3, ".pd") != 0) continue;
                }
                if (ed->fb_count >= ed->fb_cap)
                {
                    int nc = ed->fb_cap ? ed->fb_cap * 2 : 64;
                    PdDirEntry *nb = (PdDirEntry *)realloc(ed->fb_entries, sizeof(PdDirEntry) * (size_t)nc);
                    if (!nb) break;
                    ed->fb_entries = nb;
                    ed->fb_cap = nc;
                }
                ed_copy(ed->fb_entries[ed->fb_count].name, 256, nm);
                ed->fb_entries[ed->fb_count].is_dir = is_dir;
                ed->fb_count++;
            } while (FindNextFileA(h, &fd));
            FindClose(h);
        }
    }
#else
    {
        DIR *d = opendir(ed->fb_dir);
        if (d)
        {
            struct dirent *de;
            while ((de = readdir(d)) != NULL)
            {
                char path[1024];
                struct stat st;
                size_t nl;
                if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
                snprintf(path, sizeof path, "%s/%s", ed->fb_dir, de->d_name);
                if (stat(path, &st) != 0) continue;
                nl = strlen(de->d_name);
                if (!S_ISDIR(st.st_mode))
                {
                    if (nl < 3 || strcmp(de->d_name + nl - 3, ".pd") != 0) continue;
                }
                if (ed->fb_count >= ed->fb_cap)
                {
                    int nc = ed->fb_cap ? ed->fb_cap * 2 : 64;
                    PdDirEntry *nb = (PdDirEntry *)realloc(ed->fb_entries, sizeof(PdDirEntry) * (size_t)nc);
                    if (!nb) break;
                    ed->fb_entries = nb;
                    ed->fb_cap = nc;
                }
                ed_copy(ed->fb_entries[ed->fb_count].name, 256, de->d_name);
                ed->fb_entries[ed->fb_count].is_dir = S_ISDIR(st.st_mode) ? 1 : 0;
                ed->fb_count++;
            }
            closedir(d);
        }
    }
#endif
    {
        int i, j;
        for (i = 1; i < ed->fb_count; i++)
        {
            PdDirEntry tmp = ed->fb_entries[i];
            j = i - 1;
            while (j >= 0)
            {
                PdDirEntry *a = &ed->fb_entries[j];
                int a_after_tmp = (!a->is_dir && tmp.is_dir) ||
                                  (a->is_dir == tmp.is_dir && strcmp(a->name, tmp.name) > 0);
                if (!a_after_tmp) break;
                ed->fb_entries[j + 1] = *a;
                j--;
            }
            ed->fb_entries[j + 1] = tmp;
        }
    }
}

static void ed_fb_join(char *out, int max, const char *dir, const char *name)
{
    size_t n = strlen(dir);
    const char *sep = (n > 0 && (dir[n - 1] == '/' || dir[n - 1] == '\\')) ? "" : "/";
#ifdef _WIN32
    sep = (n > 0 && (dir[n - 1] == '/' || dir[n - 1] == '\\')) ? "" : "\\";
#endif
    snprintf(out, (size_t)max, "%s%s%s", dir, sep, name);
}

static void ed_fb_open(PdEditor *ed, int mode)
{
    char clean[PD_PATCH_NAME_MAX];
    ed->fb_mode = mode;
    ed->fb_name[0] = 0;
    if (mode != FB_IMPORT)
    {
        const char *nm = ed->patch.name;
        int i = 0;
        while (nm[i] && i < (int)sizeof clean - 1)
        {
            char c = nm[i];
            if (strchr("\\/:*?\"<>|", c)) c = '_';
            clean[i] = c;
            i++;
        }
        clean[i] = 0;
        snprintf(ed->fb_name, sizeof ed->fb_name, "%s.pd", clean[0] ? clean : "Patch");
        ed_set_focus(ed, TF_FBFNAME);
    }
    else
    {
        ed_set_focus(ed, TF_NONE);
    }
    ed_fb_rebuild(ed);
}

static void ed_fb_close(PdEditor *ed)
{
    ed->fb_mode = FB_NONE;
    if (ed->focus == TF_FBDIR || ed->focus == TF_FBFNAME) ed_set_focus(ed, TF_NONE);
}

static void ed_fb_confirm(PdEditor *ed)
{
    char path[768];
    ed_fb_join(path, (int)sizeof path, ed->fb_dir, ed->fb_name);
    if (ed->fb_mode == FB_IMPORT)
    {
        PDPatch p;
        if (pd_patch_read_file(path, &p) == 0)
        {
            int idx;
            ed_user_capture(ed);   /* preserve edits to the outgoing preset */
            idx = ed_user_add(ed, &p);
            ed->user_active = idx;
            pd_instance_apply_patch(ed->inst, &p);
            ed_set_focus(ed, TF_NONE);
            pd_editor_refresh(ed);
            pd_editor_load_pad(ed, ed->sel_pad);
            {
                char msg[160];
                snprintf(msg, sizeof msg, "Imported %s", p.name);
                pd_editor_set_status(ed, msg);
            }
            ed->tab = TAB_PRESETS;
        }
        else
        {
            pd_editor_set_status(ed, "Not a Physical Drummer .pd patch");
            return;
        }
    }
    else
    {
        PDPatch p;
        size_t n = strlen(ed->fb_name);
        if (n < 4 || strcmp(ed->fb_name + n - 3, ".pd") != 0)
        {
            if (n + 4 < sizeof ed->fb_name) strcat(ed->fb_name, ".pd");
            ed_fb_join(path, (int)sizeof path, ed->fb_dir, ed->fb_name);
        }
        if (pd_instance_capture_patch(ed->inst, &p) == 0 &&
            pd_patch_write_file(path, &p, ed->fb_mode == FB_EXPORT_JSON) == 0)
        {
            char msg[160];
            snprintf(msg, sizeof msg, "Exported %s", ed->fb_name);
            pd_editor_set_status(ed, msg);
        }
        else
        {
            pd_editor_set_status(ed, "Export failed - check the folder");
            return;
        }
    }
    ed_fb_close(ed);
}

/* ---- pads / programs ---------------------------------------------------------------------- */

static int ed_pad_note(PdEditor *ed, int pad)
{
    int prog = (int)ed->params[PD_PAR_PROGRAM];
    if (pd_engine_is_pad_program(prog)) return pd_engine_pad_note(prog, pad);
    {
        static const int steps[16] = { 0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19, 21, 23, 24, 26 };
        return pd_engine_root_note(prog) + steps[pad & 15];
    }
}

static void ed_audition(PdEditor *ed, int pad, int on)
{
    if (ed->host.push_note)
        ed->host.push_note(ed->host.ud, ed_pad_note(ed, pad), on ? 110 : 0);
    if (on) ed->flash[pad] = 12;
    /* Our own audition note-ons also land in the engine ring; advance
       the cursor so the tick poller doesn't re-flash them. */
    if (!on) ed->midi_seen = pd_instance_noteon_count(ed->inst);
}

/* Link tables mirror GM_LINK in the vendored DSP (program -> table). */
static const uint8_t ED_GM_LINK[7][16][2] =
{
    { {35,36},{38,40},{42,44},{46,0},{50,0},{47,0},{45,0},{49,57},{51,59},{56,0},{39,0},{37,0},{55,0},{52,0},{60,0},{63,0} },
    { {64,0},{0,0},{63,0},{0,0},{61,0},{60,0},{0,0},{56,0},{76,0},{77,0},{75,0},{81,0},{67,0},{68,0},{70,0},{69,0} },
    { {76,0},{77,0},{75,0},{35,36},{38,40},{37,0},{43,0},{41,0},{74,0},{69,0},{0,0},{0,0},{48,0},{47,0},{45,0},{50,0} },
    { {0,0},{56,0},{81,0},{67,0},{68,0},{0,0},{55,0},{49,57},{51,59},{52,0},{42,44},{46,0},{54,0},{0,0},{0,0},{0,0} },
    { {64,0},{0,0},{63,0},{0,0},{62,0},{60,0},{61,0},{65,0},{66,0},{38,0},{37,0},{56,0},{75,0},{74,0},{70,0},{69,0} },
    { {41,0},{43,0},{45,0},{47,0},{35,36},{38,0},{40,0},{52,0},{57,0},{49,0},{55,0},{0,0},{81,0},{59,0},{54,0},{37,0} },
    { {38,40},{51,59},{43,55},{42,44},{73,74},{78,79},{76,77},{75,37},{65,66},{41,45},{63,64},{56,67},{80,81},{46,39},{53,0},{35,36} },
};

static int ed_gm_link_table(int prog)
{
    switch (prog)
    {
    case 1: return 1;  /* latin */
    case 2: return 2;  /* wood */
    case 3: return 3;  /* metal */
    case 4: return 4;  /* salsa */
    case 5: return 5;  /* orchestral */
    case 6: return 6;  /* folk */
    default: return 0;
    }
}

/* Map a sounding note to the pad-grid cell to flash (-1: none). */
static int ed_midi_flash_pad(PdEditor *ed, int note, int engine_pad)
{
    int prog = (int)ed->params[PD_PAR_PROGRAM];
    if (pd_engine_is_pad_program(prog))
    {
        if (engine_pad >= 0 && engine_pad < 16) return engine_pad;
        if (note >= 84 && note < 100) return note - 84;
        if (note >= 35 && note <= 81)
        {
            const uint8_t (*lk)[2] = ED_GM_LINK[ed_gm_link_table(prog)];
            int i;
            for (i = 0; i < 16; i++)
                if (lk[i][0] == note || lk[i][1] == note) return i;
        }
        return -1;   /* GM factory-only voice: no pad owns it */
    }
    /* keyboard programs: flash the nearest scale step shown on the keys */
    {
        static const int steps[16] = { 0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19, 21, 23, 24, 26 };
        int rel = note - pd_engine_root_note(prog);
        int i;
        for (i = 0; i < 16; i++)
            if (steps[i] == rel) return i;
        return -1;
    }
}

static void ed_inst_slot_from_kind(int kind, PDDesignSlot *out);

static void ed_set_kind(PdEditor *ed, int kind)
{
    if (kind < 0) kind = 0;
    if (kind > 17) kind = 17;
    if (kind == 0)
    {
        int prog = (int)ed->params[PD_PAR_PROGRAM];
        PDDesignSlot fs;
        memset(&fs, 0, sizeof fs);
        if (pd_engine_factory_pad(prog, ed->sel_pad, &fs)) ed->cur = fs;
        ed->cur.kind = 0;
        ed->phys_name[ed->sel_pad][0] = 0;   /* back to factory sound */
        ed->phys_draft_valid = 0;
    }
    else
    {
        int was = ed->cur.kind;
        ed->cur.kind = kind;
        if (kind == 16 && (was != 16 || ed->cur.geo.width <= 0.0f))
        {
            ed->cur.geo = PD_GEO_PRESETS[1].geo;
        }
        if (kind == 17 && (was != 17 || ed->cur.cym.diameter <= 0.0f))
        {
            ed->cur.cym.profile = CYMBAL_PROFILE_CRASH; ed->cur.cym.material = CYM_MAT_B20;
            ed->cur.cym.diameter = 42; ed->cur.cym.thickness = 1.2f;
            ed->cur.cym.bell = 0.4f; ed->cur.cym.wash = 0.5f; ed->cur.cym.strike = 0.6f;
        }
        /* Seed freq/p1/p2 from the kind defaults (firmware KINDS[id].d)
           whenever the kind actually changes to a different kind whose
           fields don't apply — the firmware rebuilds the field rows
           from the new kind's spec + defaults on every kind change. */
        if (was != kind && kind != 16 && kind != 17)
        {
            PDDesignSlot def;
            ed_inst_slot_from_kind(kind, &def);
            ed->cur.freq = def.freq;
            ed->cur.p1 = def.p1;
            ed->cur.p2 = def.p2;
        }
        if (ed->cur.gain <= 0.0f) ed->cur.gain = 1.0f;
    }
    pd_editor_push_cur(ed);
}

/* ---- unified instrument registry ----------------------------------------------------- */
/* Every instrument a pad can be, from all sources (factory pads, GM
   notes, Physical presets, Geometry starts, Designer voices), deduped
   by normalized name, sorted A-Z within each category:
   Drums, Cymbals, Metals, Percussion, Custom. Each entry carries its
   slot config and sprite cell together, so name/config/image can
   never drift apart. Keyboard-program instruments (bars) are excluded
   (they have no pads). */

static const char *const ICAT_NAMES[ICAT_COUNT] = { "Drums", "Cymbals", "Metals", "Percussion", "Custom" };

typedef struct PdInstEntry
{
    char label[64];         /* display name */
    char group[40];         /* category heading ("" = none) */
    int category;           /* ICAT_* */
    int sprite;             /* sprite cell index, -1 = none */
    int gm_note;            /* 0 = none (first GM source, if any) */
    int id;                 /* stable unique id (built-ins: 1-based index+1; user: 1000+) */
    int is_heading;         /* group heading row (not pickable) */
    PDDesignSlot slot;
} PdInstEntry;

/* User-created instruments (fork-on-edit), appended sorted into Custom. */
typedef struct
{
    int id;
    char name[64];
    int category;
    int sprite;
    PDDesignSlot slot;
} PdUserInst;

static PdUserInst *g_user_inst;
static int g_user_inst_n, g_user_inst_cap;

static PdInstEntry g_inst_cache[DD_MAX_ITEMS];
static int g_inst_count = -1;

static void ed_norm_name(char *dst, int max, const char *s);

/* sprite cell for a factory pad (program, pad) */
static int ed_factory_sprite(int program, int pad)
{
    extern int pd_editor_pad_sprite_index(int program, int pad);
    return pd_editor_pad_sprite_index(program, pad);
}

/* sprite cell for a GM note */
static int ed_gm_sprite(int note)
{
    extern int pd_editor_gm_sprite_index(int program, int note);
    return pd_editor_gm_sprite_index(0, note);
}

/* sprite cell for a Physical preset (editor family, index):
   fam0 drums -> kit row cells by index (only the 11 drum presets map
   cleanly by position); fam2 metals -> metal factory row; fam1 cymbals
   -> kit/GM cymbal cells resolved by name in the registry builder;
   fam3 percussion -> resolved by name too. Returns -1 = resolve by name. */
static int ed_phys_sprite(int fam, int idx)
{
    if (idx < 0) return -1;
    if (fam == 0) return idx < 16 ? idx : -1;    /* PD_DRUM_ITEMS order == kit-ish */
    if (fam == 2) return 64 + idx;               /* metal row (64..79) */
    return -1;
}

static void ed_inst_slot_from_kind(int kind, PDDesignSlot *out)
{
    const KindSpec *ks = pd_editor_kind_spec(kind);
    (void)ks;
    memset(out, 0, sizeof *out);
    out->kind = (uint8_t)kind;
    out->gain = 1.0f;
    switch (kind)
    {
    case 1: out->freq = 52; out->p1 = 2.2f; out->p2 = 0.45f; break;
    case 2: out->freq = 190; out->p2 = 0.3f; out->pan = 0.05f; break;
    case 6: out->p1 = 2; break;
    case 7: out->freq = 200; out->p1 = 0.5f; out->p2 = 0.45f; break;
    case 8: out->freq = 1100; out->p1 = 0.1f; out->p2 = 0.12f; break;
    case 9: out->freq = 540; out->p1 = 7; break;
    case 10: out->freq = 6000; out->p1 = 0.2f; out->p2 = 1.0f; break;
    case 12: out->freq = 200; out->p1 = 0.5f; break;
    case 13: out->freq = 4800; out->p1 = 10; out->p2 = 0.02f; break;
    case 14: out->freq = 2600; out->p1 = 0.2f; break;
    case 15: out->freq = 330; out->p1 = 0.5f; break;
    case 16: out->geo = PD_GEO_PRESETS[1].geo; break;
    case 17:
        out->cym.profile = CYMBAL_PROFILE_CRASH; out->cym.material = CYM_MAT_B20;
        out->cym.diameter = 42; out->cym.thickness = 1.2f;
        out->cym.bell = 0.5f; out->cym.wash = 0.5f; out->cym.strike = 0.5f;
        break;
    default: break;
    }
}

/* Build order: factory pads, GM notes, Physical presets, Geometry
   starting points, Designer voices. Duplicates (same normalized name)
   merge: higher-priority slot config wins, sprite/gm_note fill in.
   Final list: category headings (Drums, Cymbals, Metals, Percussion,
   Custom), entries A-Z within each category. */

static void ed_inst_norm(char *dst, int max, const char *s)
{
    int n = 0;
    if (!s) s = "";
    for (; *s && n < max - 1; s++)
    {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) dst[n++] = (char)c;
        else if (c >= 'A' && c <= 'Z') dst[n++] = (char)(c - 'A' + 'a');
    }
    dst[n] = 0;
}

static int ed_inst_classify(const char *name, int kind, int hint)
{
    char nbuf[80];
    if (hint >= 0) return hint;
    if (kind == 17) return ICAT_CYMBALS;
    ed_inst_norm(nbuf, (int)sizeof nbuf, name);
    if (strstr(nbuf, "hat") || strstr(nbuf, "crash") || strstr(nbuf, "ride") ||
        strstr(nbuf, "splash") || strstr(nbuf, "china") || strstr(nbuf, "cymbal") ||
        strstr(nbuf, "piatti") || strstr(nbuf, "suspended"))
        return ICAT_CYMBALS;
    if (strstr(nbuf, "cowbell") || strstr(nbuf, "triangle") || strstr(nbuf, "agogo") ||
        strstr(nbuf, "bell") || strstr(nbuf, "anvil") || strstr(nbuf, "crotale") ||
        strstr(nbuf, "chime") || strstr(nbuf, "gong") || strstr(nbuf, "tamtam") ||
        strstr(nbuf, "finger"))
        return ICAT_METALS;
    if (strstr(nbuf, "conga") || strstr(nbuf, "bongo") || strstr(nbuf, "quinto") ||
        strstr(nbuf, "tumba") || strstr(nbuf, "timbale") || strstr(nbuf, "paila") ||
        strstr(nbuf, "cascara") || strstr(nbuf, "campana") || strstr(nbuf, "clave") ||
        strstr(nbuf, "guiro") || strstr(nbuf, "maraca") || strstr(nbuf, "cabasa") ||
        strstr(nbuf, "shaker") || strstr(nbuf, "block") || strstr(nbuf, "cajon") ||
        strstr(nbuf, "slit") || strstr(nbuf, "castanet") || strstr(nbuf, "slapstick") ||
        strstr(nbuf, "bodhran") || strstr(nbuf, "bones") || strstr(nbuf, "spoon") ||
        strstr(nbuf, "washboard") || strstr(nbuf, "jew") || strstr(nbuf, "wood") ||
        strstr(nbuf, "tabor") || strstr(nbuf, "rattle") || strstr(nbuf, "dulcimer") ||
        strstr(nbuf, "stomp") || strstr(nbuf, "hand") || strstr(nbuf, "slap") ||
        strstr(nbuf, "whistle") || strstr(nbuf, "cuica") || strstr(nbuf, "vibraslap") ||
        strstr(nbuf, "tambourine"))
        return ICAT_PERCUSSION;
    return ICAT_DRUMS;
}

/* Sprite cell for an instrument name: factory pad name match first
   (substring either way), then GM name match. Encoded 200+idx for GM. */
static int ed_sprite_by_name(const char *name)
{
    static const int prog_order[9] = { 0, 1, 2, 3, 4, 5, 6, 7, 16 };
    char nn[80];
    int pi, pad, note;
    ed_inst_norm(nn, (int)sizeof nn, name);
    if (!nn[0]) return -1;
    for (pi = 0; pi < 9; pi++)
    {
        int p = prog_order[pi];
        for (pad = 0; pad < 16; pad++)
        {
            char fn[80];
            ed_inst_norm(fn, (int)sizeof fn, pd_engine_factory_pad_name(p, pad));
            if (fn[0] && (strcmp(fn, nn) == 0 || strstr(nn, fn) || strstr(fn, nn)))
                return ed_factory_sprite(p, pad);
        }
    }
    for (note = 35; note <= 81; note++)
    {
        char gn[80];
        ed_inst_norm(gn, (int)sizeof gn, pd_engine_gm_name(note));
        if (gn[0] && (strcmp(gn, nn) == 0 || strstr(nn, gn) || strstr(gn, nn)))
        {
            int gi = ed_gm_sprite(note);
            return gi >= 0 ? 200 + gi : -1;
        }
    }
    return -1;
}

typedef struct
{
    char name[64];
    int cat;
    int sprite;
    int gm_note;
    int prio;
    PDDesignSlot slot;
} EdInstCand;

static EdInstCand g_cand[512];
static int g_cand_n;

static void ed_inst_cand_add(const char *name, int cat, int sprite,
                             const PDDesignSlot *slot, int gm_note, int prio)
{
    char nn[80];
    int i;
    if (!name || !name[0] || g_cand_n >= 512) return;
    ed_inst_norm(nn, (int)sizeof nn, name);
    for (i = 0; i < g_cand_n; i++)
    {
        char en[80];
        ed_inst_norm(en, (int)sizeof en, g_cand[i].name);
        if (strcmp(en, nn) == 0)
        {
            if (g_cand[i].sprite < 0 && sprite >= 0) g_cand[i].sprite = sprite;
            if (g_cand[i].gm_note == 0 && gm_note) g_cand[i].gm_note = gm_note;
            if (g_cand[i].cat == ICAT_CUSTOM && cat != ICAT_CUSTOM) g_cand[i].cat = cat;
            if (prio > g_cand[i].prio)
            {
                g_cand[i].slot = *slot;
                g_cand[i].prio = prio;
                if (cat != ICAT_CUSTOM) g_cand[i].cat = cat;
            }
            return;
        }
    }
    i = g_cand_n++;
    memset(&g_cand[i], 0, sizeof g_cand[i]);
    ed_copy(g_cand[i].name, (int)sizeof g_cand[i].name, name);
    g_cand[i].cat = cat;
    g_cand[i].sprite = sprite;
    g_cand[i].gm_note = gm_note;
    g_cand[i].prio = prio;
    g_cand[i].slot = *slot;
}

static int ed_inst_cmp_cand(const void *pa, const void *pb)
{
    const EdInstCand *a = (const EdInstCand *)pa;
    const EdInstCand *b = (const EdInstCand *)pb;
    char na[80], nb[80];
    int c;
    if (a->cat != b->cat) return a->cat - b->cat;
    ed_inst_norm(na, (int)sizeof na, a->name);
    ed_inst_norm(nb, (int)sizeof nb, b->name);
    c = strcmp(na, nb);
    return c ? c : strcmp(a->name, b->name);
}

static const PdInstEntry *ed_inst_list(int *count)
{
    int n = 0, i, note, k;
    if (g_inst_count >= 0) { *count = g_inst_count; return g_inst_cache; }
    memset(g_inst_cache, 0, sizeof g_inst_cache);
    g_cand_n = 0;

    /* factory pads (all pad programs) */
    {
        static const int prog_order[9] = { 0, 1, 2, 3, 4, 5, 6, 7, 16 };
        int pi, pad;
        for (pi = 0; pi < 9; pi++)
        {
            int p = prog_order[pi];
            for (pad = 0; pad < 16; pad++)
            {
                PDDesignSlot fs;
                const char *nm;
                memset(&fs, 0, sizeof fs);
                if (!pd_engine_factory_pad(p, pad, &fs)) continue;
                nm = pd_engine_factory_pad_name(p, pad);
                ed_inst_cand_add(nm, ed_inst_classify(nm, fs.kind, -1),
                                 ed_factory_sprite(p, pad), &fs, 0, 2);
            }
        }
    }
    /* GM notes */
    for (note = 35; note <= 81; note++)
    {
        PDDesignSlot gm;
        const char *nm;
        int gi;
        memset(&gm, 0, sizeof gm);
        if (!pd_engine_gm_instrument(note, &gm)) continue;
        nm = pd_engine_gm_name(note);
        gi = ed_gm_sprite(note);
        ed_inst_cand_add(nm, ed_inst_classify(nm, gm.kind, -1),
                         gi >= 0 ? 200 + gi : -1, &gm, note, 1);
    }
    /* Physical presets */
    for (i = 0; i < PD_DRUM_ITEM_COUNT; i++)
    {
        PDDesignSlot s; memset(&s, 0, sizeof s);
        s.kind = 16; s.geo = PD_DRUM_ITEMS[i].geo; s.pan = PD_DRUM_ITEMS[i].pan; s.gain = 1.0f;
        ed_inst_cand_add(PD_DRUM_ITEMS[i].name, ICAT_DRUMS, -1, &s, 0, 3);
    }
    for (i = 0; i < PD_METAL_ITEM_COUNT; i++)
    {
        PDDesignSlot s; memset(&s, 0, sizeof s);
        s.kind = 16; s.geo = PD_METAL_ITEMS[i].geo; s.pan = PD_METAL_ITEMS[i].pan; s.gain = 1.0f;
        ed_inst_cand_add(PD_METAL_ITEMS[i].name, ICAT_METALS, -1, &s, 0, 3);
    }
    for (i = 0; i < PD_CYM_ITEM_COUNT; i++)
    {
        PDDesignSlot s; memset(&s, 0, sizeof s);
        s.kind = 17; s.cym = PD_CYM_ITEMS[i].cym; s.pan = PD_CYM_ITEMS[i].pan; s.gain = 1.0f;
        ed_inst_cand_add(PD_CYM_ITEMS[i].name, ICAT_CYMBALS, -1, &s, 0, 3);
    }
    for (i = 0; i < PD_PERC_ITEM_COUNT; i++)
    {
        PDDesignSlot s; int kind; float f, p1, p2;
        memset(&s, 0, sizeof s);
        pd_perc_low(PD_PERC_ITEMS[i].model, PD_PERC_ITEMS[i].size, PD_PERC_ITEMS[i].damping,
                    PD_PERC_ITEMS[i].strike, PD_PERC_ITEMS[i].material, &kind, &f, &p1, &p2);
        s.kind = (uint8_t)kind; s.freq = f; s.p1 = p1; s.p2 = p2;
        s.pan = PD_PERC_ITEMS[i].pan; s.gain = 1.0f;
        ed_inst_cand_add(PD_PERC_ITEMS[i].name, ICAT_PERCUSSION, -1, &s, 0, 3);
    }
    /* Geometry starting points */
    for (i = 0; i < PD_GEO_PRESET_COUNT; i++)
    {
        PDDesignSlot s; memset(&s, 0, sizeof s);
        s.kind = 16; s.geo = PD_GEO_PRESETS[i].geo; s.gain = 1.0f;
        ed_inst_cand_add(PD_GEO_PRESETS[i].name,
                         ed_inst_classify(PD_GEO_PRESETS[i].name, 16, -1), -1, &s, 0, 1);
    }
    /* Designer voices (raw KINDS defaults, kind 11 Bar excluded) */
    for (k = 1; k <= 17; k++)
    {
        PDDesignSlot s;
        const char *nm;
        int hint = -1;
        if (k == 11) continue;
        ed_inst_slot_from_kind(k, &s);
        nm = pd_editor_kind_spec(k)->name;
        if (k == 16) hint = ICAT_DRUMS;
        if (k == 17) hint = ICAT_CYMBALS;
        ed_inst_cand_add(nm, ed_inst_classify(nm, k, hint), -1, &s, 0, 0);
    }

    /* resolve missing sprites by name, then sort A-Z per category */
    for (i = 0; i < g_cand_n; i++)
        if (g_cand[i].sprite < 0)
            g_cand[i].sprite = ed_sprite_by_name(g_cand[i].name);
    qsort(g_cand, (size_t)g_cand_n, sizeof g_cand[0], ed_inst_cmp_cand);

    /* emit with category headings */
    {
        int cat;
        for (cat = 0; cat < ICAT_COUNT && n < DD_MAX_ITEMS; cat++)
        {
            PdInstEntry *h = &g_inst_cache[n++];
            memset(h, 0, sizeof *h);
            h->is_heading = 1;
            h->category = cat;
            h->sprite = -1;
            ed_copy(h->group, (int)sizeof h->group, ICAT_NAMES[cat]);
            ed_copy(h->label, (int)sizeof h->label, ICAT_NAMES[cat]);
            for (i = 0; i < g_cand_n && n < DD_MAX_ITEMS; i++)
            {
                PdInstEntry *e;
                if (g_cand[i].cat != cat) continue;
                e = &g_inst_cache[n++];
                memset(e, 0, sizeof *e);
                e->category = cat;
                e->sprite = g_cand[i].sprite;
                e->gm_note = g_cand[i].gm_note;
                e->slot = g_cand[i].slot;
                ed_copy(e->group, (int)sizeof e->group, ICAT_NAMES[cat]);
                ed_copy(e->label, (int)sizeof e->label, g_cand[i].name);
            }
        }
    }
    /* assign stable ids to built-ins */
    {
        int i2;
        for (i2 = 0; i2 < n; i2++)
            if (!g_inst_cache[i2].is_heading)
                g_inst_cache[i2].id = i2 + 1;
    }
    /* append user instruments (sorted into Custom, after built-ins keep
       stable ids: heading recomputed below) */
    if (g_user_inst_n > 0)
    {
        int cat;
        /* collect current entries */
        static PdInstEntry tmp[DD_MAX_ITEMS];
        int m = n, i2;
        memcpy(tmp, g_inst_cache, sizeof(PdInstEntry) * (size_t)n);
        n = 0;
        for (cat = 0; cat < ICAT_COUNT; cat++)
        {
            PdInstEntry *h;
            memset(&g_inst_cache[n], 0, sizeof *h);
            h = &g_inst_cache[n++];
            h->is_heading = 1;
            h->category = cat;
            h->sprite = -1;
            ed_copy(h->group, (int)sizeof h->group, ICAT_NAMES[cat]);
            ed_copy(h->label, (int)sizeof h->label, ICAT_NAMES[cat]);
            for (i2 = 0; i2 < m && n < DD_MAX_ITEMS; i2++)
                if (!tmp[i2].is_heading && tmp[i2].category == cat)
                    g_inst_cache[n++] = tmp[i2];
            for (i2 = 0; i2 < g_user_inst_n && n < DD_MAX_ITEMS; i2++)
            {
                PdInstEntry *e;
                if (g_user_inst[i2].category != cat) continue;
                e = &g_inst_cache[n++];
                memset(e, 0, sizeof *e);
                e->id = g_user_inst[i2].id;
                e->category = cat;
                e->sprite = g_user_inst[i2].sprite;
                e->slot = g_user_inst[i2].slot;
                ed_copy(e->group, (int)sizeof e->group, ICAT_NAMES[cat]);
                ed_copy(e->label, (int)sizeof e->label, g_user_inst[i2].name);
            }
        }
    }
    g_inst_count = n;
    *count = n;
    return g_inst_cache;
}

static void ed_inst_rebuild(void)
{
    g_inst_count = -1;
}

int pd_editor_inst_add_user(PdEditor *ed, const char *name, int category, const PDDesignSlot *slot)
{
    PdUserInst *u;
    int id, count;
    const PdInstEntry *list;
    if (!ed || !slot) return -1;
    if (g_user_inst_n >= g_user_inst_cap)
    {
        int nc = g_user_inst_cap ? g_user_inst_cap * 2 : 16;
        PdUserInst *np = (PdUserInst *)realloc(g_user_inst, sizeof(PdUserInst) * (size_t)nc);
        if (!np) return -1;
        g_user_inst = np;
        g_user_inst_cap = nc;
    }
    if (ed->inst_next_id < 1000) ed->inst_next_id = 1000;
    id = ed->inst_next_id++;
    u = &g_user_inst[g_user_inst_n++];
    memset(u, 0, sizeof *u);
    u->id = id;
    u->category = (category >= 0 && category < ICAT_COUNT) ? category : ICAT_CUSTOM;
    u->slot = *slot;
    ed_copy(u->name, (int)sizeof u->name, name && name[0] ? name : "Custom instrument");
    u->sprite = ed_sprite_by_name(u->name);
    if (u->sprite < 0) u->sprite = ed_sprite_by_name(pd_editor_kind_spec(slot->kind)->name);
    ed_inst_rebuild();
    list = ed_inst_list(&count);
    {
        int i;
        for (i = 0; i < count; i++)
        {
            if (!list[i].is_heading && list[i].id == id) return i;
        }
    }
    return -1;
}

int pd_editor_inst_id_of(int idx)
{
    int count;
    const PdInstEntry *list = ed_inst_list(&count);
    if (idx < 0 || idx >= count || list[idx].is_heading) return -1;
    return list[idx].id;
}

int pd_editor_inst_for_id(int id)
{
    int count, i;
    const PdInstEntry *list = ed_inst_list(&count);
    if (id <= 0) return -1;
    for (i = 0; i < count; i++)
        if (!list[i].is_heading && list[i].id == id) return i;
    return -1;
}

void pd_editor_inst_touch(PdEditor *ed, int pad)
{
    if (ed && pad >= 0 && pad < 16) ed->pad_inst_dirty[pad] = 1;
}

static int ed_inst_find_name(const char *name)
{
    int count, i;
    const PdInstEntry *list;
    char nn[80];
    if (!name || !name[0]) return -1;
    list = ed_inst_list(&count);
    ed_inst_norm(nn, (int)sizeof nn, name);
    for (i = 0; i < count; i++)
    {
        char en[80];
        if (list[i].is_heading) continue;
        ed_inst_norm(en, (int)sizeof en, list[i].label);
        if (strcmp(en, nn) == 0) return i;
    }
    for (i = 0; i < count; i++)
    {
        char en[80];
        if (list[i].is_heading) continue;
        ed_inst_norm(en, (int)sizeof en, list[i].label);
        if (strstr(en, nn) || strstr(nn, en)) return i;
    }
    return -1;
}

int pd_editor_inst_count(void)
{
    int count = 0;
    (void)ed_inst_list(&count);
    return count;
}

const char *pd_editor_inst_name(int idx)
{
    int count;
    const PdInstEntry *list = ed_inst_list(&count);
    if (idx < 0 || idx >= count) return "";
    return list[idx].label;
}

const char *pd_editor_inst_category(int idx)
{
    int count;
    const PdInstEntry *list = ed_inst_list(&count);
    if (idx < 0 || idx >= count || list[idx].category < 0 || list[idx].category >= ICAT_COUNT) return "";
    return ICAT_NAMES[list[idx].category];
}

int pd_editor_inst_sprite(int idx)
{
    int count;
    const PdInstEntry *list = ed_inst_list(&count);
    if (idx < 0 || idx >= count) return -1;
    return list[idx].sprite;
}

int pd_editor_pad_inst(PdEditor *ed, int pad)
{
    int idx;
    if (!ed || pad < 0 || pad > 15) return -1;
    if (ed->pad_inst[pad] >= 0) return ed->pad_inst[pad];
    idx = pd_editor_inst_index_for_pad(ed, pad);
    if (idx < 0)
    {
        const char *nm = pd_editor_pad_display_name(ed, pad);
        if (nm && nm[0]) idx = ed_inst_find_name(nm);
    }
    if (idx >= 0) ed->pad_inst[pad] = idx;
    return idx;
}

int pd_editor_inst_for_category(int cat, int nth)
{
    int count, i, seen = 0;
    const PdInstEntry *list = ed_inst_list(&count);
    if (cat < 0 || nth < 0) return -1;
    for (i = 0; i < count; i++)
    {
        if (list[i].is_heading || list[i].category != cat) continue;
        if (seen == nth) return i;
        seen++;
    }
    return -1;
}

int pd_editor_inst_category_count(int cat)
{
    int count, i, n = 0;
    const PdInstEntry *list = ed_inst_list(&count);
    if (cat < 0) return 0;
    for (i = 0; i < count; i++)
        if (!list[i].is_heading && list[i].category == cat) n++;
    return n;
}

int pd_editor_inst_position_in_category(int idx)
{
    int count, i, pos = 0;
    const PdInstEntry *list = ed_inst_list(&count);
    if (idx < 0 || idx >= count || list[idx].is_heading) return -1;
    for (i = 0; i < idx; i++)
        if (!list[i].is_heading && list[i].category == list[idx].category) pos++;
    return pos;
}

/* Map a registry category to the Physical Designer editor family that
   renders its controls (drums/metals differ only in shape/material
   defaults; both use the geometry knobs). */
static int ed_iccat_to_physfam(int cat)
{
    switch (cat)
    {
    case ICAT_CYMBALS: return 1;
    case ICAT_METALS: return 2;
    case ICAT_PERCUSSION: return 3;
    default: return 0;   /* drums + custom use geometry editor */
    }
}

static int ed_slot_matches(const PDDesignSlot *a, const PDDesignSlot *b)
{
    if (a->kind != b->kind) return 0;
    if (a->kind == 16)
        return a->geo.shape == b->geo.shape && a->geo.material == b->geo.material &&
               a->geo.width == b->geo.width && a->geo.height == b->geo.height &&
               a->geo.depth == b->geo.depth && a->geo.tension == b->geo.tension;
    if (a->kind == 17)
        return a->cym.profile == b->cym.profile && a->cym.material == b->cym.material &&
               a->cym.diameter == b->cym.diameter && a->cym.thickness == b->cym.thickness;
    return a->freq == b->freq && a->p1 == b->p1 && a->p2 == b->p2 && a->pan == b->pan;
}

int pd_editor_inst_index_for_pad(PdEditor *ed, int pad)
{
    int count, i;
    const PdInstEntry *list = ed_inst_list(&count);
    PDDesignSlot want;
    memset(&want, 0, sizeof want);
    if (pad == ed->sel_pad && ed->cur_designed) want = ed->cur;
    else
    {
        if (!ed->patch.slots[pad].kind) return -1;
        want.kind = ed->patch.slots[pad].kind;
        want.freq = ed->patch.slots[pad].freq;
        want.p1 = ed->patch.slots[pad].p1;
        want.p2 = ed->patch.slots[pad].p2;
        want.pan = ed->patch.slots[pad].pan;
        want.gain = ed->patch.slots[pad].gain;
        want.geo = ed->patch.geo[pad];
        want.cym = ed->patch.cym[pad];
        want.ens = ed->patch.ens[pad];
    }
    for (i = 0; i < count; i++)
        if (!list[i].is_heading && ed_slot_matches(&list[i].slot, &want)) return i;
    return -1;
}

/* ---- knobs ------------------------------------------------------------------------- */

static int ed_field_log(int field)
{
    return field == DF_FREQ;
}

/* Knob drag: relative vertical drag from the grab point (160 logical px
   = full range). drag_start_t holds the normalized value at grab. */
static void ed_knob_drag_to(PdEditor *ed, float ly)
{
    float t = ed_clampf(ed->drag_start_t + (ed->drag_start_ly - ly) / 160.0f, 0.0f, 1.0f);
    if (ed->drag_kind == DRAG_SLIDER_PARAM)
    {
        const PdParamDef *d = pd_editor_param(ed->drag_id);
        float v;
        if (!d) return;
        v = pd_param_clamp(ed->drag_id, d->min + t * (d->max - d->min));
        ed_host_set(ed, ed->drag_id, v);
    }
    else if (ed->drag_kind == DRAG_SLIDER_FIELD)
    {
        float mn, mx, v;
        pd_editor_field_range(ed, ed->drag_id, &mn, &mx);
        if (ed_field_log(ed->drag_id) && mn > 0.0f)
            v = (float)exp(log((double)mn) + t * (log((double)mx) - log((double)mn)));
        else
            v = mn + t * (mx - mn);
        pd_editor_field_set(ed, ed->drag_id, v);
    }
}

static float ed_knob_start_t(PdEditor *ed, int kind, int id)
{
    if (kind == DRAG_SLIDER_PARAM)
    {
        const PdParamDef *d = pd_editor_param(id);
        if (!d || d->max <= d->min) return 0.0f;
        return ed_clampf((ed->params[id] - d->min) / (d->max - d->min), 0.0f, 1.0f);
    }
    {
        float mn, mx, v;
        pd_editor_field_range(ed, id, &mn, &mx);
        v = pd_editor_field_get(ed, id);
        if (ed_field_log(id) && mn > 0.0f && mx > mn)
            return ed_clampf((float)((log((double)v) - log((double)mn)) / (log((double)mx) - log((double)mn))), 0.0f, 1.0f);
        if (mx <= mn) return 0.0f;
        return ed_clampf((v - mn) / (mx - mn), 0.0f, 1.0f);
    }
}

/* ---- events ------------------------------------------------------------------------------- */

static int ed_hit_pad(float lx, float ly)
{
    int col, row;
    float gx = lx - ED_PAD_X0, gy = ly - ED_PAD_Y0;
    if (gx < 0 || gy < 0) return -1;
    col = (int)(gx / (ED_PAD_W + ED_PAD_GAP));
    row = (int)(gy / (ED_PAD_H + ED_PAD_GAP));
    if (col < 0 || col > 3 || row < 0 || row > 3) return -1;
    if (ed_in_rect(lx, ly, ED_PAD_X0 + col * (ED_PAD_W + ED_PAD_GAP),
                   ED_PAD_Y0 + row * (ED_PAD_H + ED_PAD_GAP), ED_PAD_W, ED_PAD_H))
        return (3 - row) * 4 + col;   /* pad 1 bottom-left, like the device */
    return -1;
}

/* Guess the Physical Designer family from the pad's current design
   (firmware pdGuessFamily/pdFromDesign). */
static int ed_guess_family(const PDDesignSlot *d)
{
    int k = d->kind;
    if (k == 17) return 1;
    if (k == 16) return d->geo.material >= 4 ? 2 : 0;
    if (k == 4 || k == 5 || k == 6) return 1;
    if (k == 9) return 2;
    if (k == 3 || k == 8 || k == 10 || k == 13 || k == 14 || k == 15) return 3;
    return 0;
}

static const char *ed_phys_item_name(int fam, int idx)
{
    switch (fam)
    {
    case 0: return (idx >= 0 && idx < PD_DRUM_ITEM_COUNT) ? PD_DRUM_ITEMS[idx].name : "";
    case 2: return (idx >= 0 && idx < PD_METAL_ITEM_COUNT) ? PD_METAL_ITEMS[idx].name : "";
    case 1: return (idx >= 0 && idx < PD_CYM_ITEM_COUNT) ? PD_CYM_ITEMS[idx].name : "";
    default: return (idx >= 0 && idx < PD_PERC_ITEM_COUNT) ? PD_PERC_ITEMS[idx].name : "";
    }
}

/* firmware pdNorm(): lowercase alphanumerics only */
static void ed_name_norm(char *dst, int max, const char *s)
{
    int n = 0;
    if (!s) s = "";
    for (; *s && n < max - 1; s++)
    {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) dst[n++] = (char)c;
        else if (c >= 'A' && c <= 'Z') dst[n++] = (char)(c - 'A' + 'a');
    }
    dst[n] = 0;
}

/* First item whose normalized name matches `name` (exact when partial=0,
   substring either way when partial=1, like firmware pdGuessItem). */
static int ed_name_guess_item(int fam, int count, const char *name, int partial)
{
    char nn[80];
    int i;
    ed_name_norm(nn, (int)sizeof nn, name);
    if (!nn[0]) return -1;
    for (i = 0; i < count; i++)
    {
        char in[80];
        ed_name_norm(in, (int)sizeof in, ed_phys_item_name(fam, i));
        if (partial ? (strstr(in, nn) || strstr(nn, in)) : (strcmp(in, nn) == 0)) return i;
    }
    return -1;
}

/* Guess which preset in a family best matches the current design.
   Firmware pdGuessItem: stored-phys id, then factory pad name (exact,
   then partial), then first item. Our slots store no phys id, so an
   exact geometry/cymbal match stands in for it (designed presets),
   and the pad's display name is tried too so an instrument chosen
   from the Available list (GM/factory) still guesses its preset. */
static int ed_guess_item(PdEditor *ed, int fam)
{
    int count = fam == 0 ? PD_DRUM_ITEM_COUNT : fam == 2 ? PD_METAL_ITEM_COUNT :
                fam == 1 ? PD_CYM_ITEM_COUNT : PD_PERC_ITEM_COUNT;
    int i, hit;
    const char *fn = pd_engine_factory_pad_name((int)ed->params[PD_PAR_PROGRAM], ed->sel_pad);
    char disp[64];
    ed_copy(disp, (int)sizeof disp, pd_editor_pad_display_name(ed, ed->sel_pad));

    if (ed->cur_designed)
    {
        /* exact geometry/cymbal match (a designed physical preset) */
        for (i = 0; i < count; i++)
        {
            if (fam == 0 && ed->cur.kind == 16 &&
                memcmp(&ed->cur.geo, &PD_DRUM_ITEMS[i].geo, sizeof(PDGeometry)) == 0) return i;
            if (fam == 2 && ed->cur.kind == 16 &&
                memcmp(&ed->cur.geo, &PD_METAL_ITEMS[i].geo, sizeof(PDGeometry)) == 0) return i;
            if (fam == 1 && ed->cur.kind == 17 &&
                memcmp(&ed->cur.cym, &PD_CYM_ITEMS[i].cym, sizeof(PDCymGeometry)) == 0) return i;
        }
    }
    /* firmware: by factory pad name, exact then partial */
    if ((hit = ed_name_guess_item(fam, count, fn, 0)) >= 0) return hit;
    if ((hit = ed_name_guess_item(fam, count, disp, 0)) >= 0) return hit;
    if ((hit = ed_name_guess_item(fam, count, fn, 1)) >= 0) return hit;
    if ((hit = ed_name_guess_item(fam, count, disp, 1)) >= 0) return hit;
    return 0;
}

static void ed_phys_perc_seed(PdEditor *ed);
static void ed_phys_sync_design(PdEditor *ed);

static void ed_open_dialog(PdEditor *ed, int dlg)
{
    /* Always re-read the selected pad's live design (firmware
       renderDesigner() reads current(sel) fresh on open). */
    pd_editor_sync_params(ed);
    pd_editor_load_pad(ed, ed->sel_pad);
    /* Pad title field (firmware): the buffer holds ONLY the stored
       custom title (load_pad copied it); the derived name is shown as
       a faint placeholder by the draw code. Seeding the buffer with
       the derived name made later blur-commits freeze it as a custom
       title, and designer value tweaks then appeared to rename pads. */
    if (ed->focus != TF_PADTITLE)
    {
        ed_copy(ed->pad_title_buf, (int)sizeof ed->pad_title_buf, ed->patch.padNames[ed->sel_pad]);
        ed_copy(ed->pad_name_buf, (int)sizeof ed->pad_name_buf, ed->patch.padNames[ed->sel_pad]);
    }
    ed->dialog = dlg;
    ed->dd_open = DD_NONE;
    ed->dd_scroll = 0;
    if (dlg == DLG_PHYS)
    {
        /* firmware openPhysical(): pdFromDesign() picks family+item,
           then renderPhysical() drafts pdDesign() — the preset's values
           (or the pad's own geometry) are on screen immediately. */
        int fam = ed_guess_family(&ed->cur);
        int inst = pd_editor_pad_inst(ed, ed->sel_pad);
        ed->phys_family = fam;
        if (inst >= 0)
        {
            const PdInstEntry *list;
            int count;
            list = ed_inst_list(&count);
            if (inst < count && !list[inst].is_heading)
            {
                ed->phys_registry = inst;
                ed->phys_family = ed_iccat_to_physfam(list[inst].category);
                /* phys_item = position within the category list */
                ed->phys_item = 0;
                {
                    int i;
                    for (i = 0; i < inst; i++)
                        if (!list[i].is_heading && list[i].category == list[inst].category)
                            ed->phys_item++;
                }
                /* scroll so the selected instrument is visible */
                ed->phys_scroll = ed->phys_item > 7 ? ed->phys_item - 7 : 0;
            }
        }
        else
        {
            ed->phys_item = ed_guess_item(ed, fam);
            ed->phys_scroll = 0;
        }
        ed->phys_rscroll = 0;
        if (ed->phys_family == 3) ed_phys_perc_seed(ed);
        ed_phys_sync_design(ed);
        pd_editor_sync_params(ed);
    }
}

static void ed_close_dialog(PdEditor *ed)
{
    ed->dialog = DLG_NONE;
    ed->dd_open = DD_NONE;
    ed->phys_draft_valid = 0;
    ed->phys_draft_name[0] = 0;
    ed_blur(ed);
    pd_editor_load_pad(ed, ed->sel_pad);
}

/* physical designer: (re)seed the percussion working values from the preset */
static void ed_phys_perc_seed(PdEditor *ed)
{
    int idx = ed->phys_item;
    /* registry selection: seed from the matching perc preset by name */
    if (ed->phys_registry >= 0)
    {
        int count, i;
        const PdInstEntry *list = ed_inst_list(&count);
        if (ed->phys_registry < count)
        {
            const char *nm = list[ed->phys_registry].label;
            char nn[80];
            ed_inst_norm(nn, (int)sizeof nn, nm);
            for (i = 0; i < PD_PERC_ITEM_COUNT; i++)
            {
                char pn[80];
                ed_inst_norm(pn, (int)sizeof pn, PD_PERC_ITEMS[i].name);
                if (strcmp(pn, nn) == 0)
                {
                    ed->phys_perc_size = PD_PERC_ITEMS[i].size;
                    ed->phys_perc_damp = PD_PERC_ITEMS[i].damping;
                    ed->phys_perc_strike = PD_PERC_ITEMS[i].strike;
                    ed->phys_perc_material = PD_PERC_ITEMS[i].material;
                    return;
                }
            }
        }
    }
    if (idx < 0 || idx >= PD_PERC_ITEM_COUNT) return;
    ed->phys_perc_size = PD_PERC_ITEMS[idx].size;
    ed->phys_perc_damp = PD_PERC_ITEMS[idx].damping;
    ed->phys_perc_strike = PD_PERC_ITEMS[idx].strike;
    ed->phys_perc_material = PD_PERC_ITEMS[idx].material;
}

static void ed_phys_recompute_perc(PdEditor *ed)
{
    int idx = ed->phys_item;
    int kind; float f, p1, p2;
    if (idx < 0 || idx >= PD_PERC_ITEM_COUNT) return;
    pd_perc_low(PD_PERC_ITEMS[idx].model, ed->phys_perc_size, ed->phys_perc_damp,
                ed->phys_perc_strike, ed->phys_perc_material, &kind, &f, &p1, &p2);
    ed->cur.kind = (uint8_t)kind;
    ed->cur.freq = f; ed->cur.p1 = p1; ed->cur.p2 = p2;
    pd_editor_push_cur(ed);
}

/* physical designer: load a browser preset into the working design.
   commit=1 writes it to the pad now (pick/reset); commit=0 only drafts
   it into ed->cur, like firmware pdDesign() — merely opening the
   designer or switching category must not change the pad's sound. */
static void ed_phys_apply_item_ex(PdEditor *ed, int commit)
{
    int count;
    const PdInstEntry *list;
    int inst = ed->phys_registry;
    PDDesignSlot s;
    float pan, gain, ens;
    if (inst < 0) return;
    list = ed_inst_list(&count);
    if (inst >= count || list[inst].is_heading) return;
    pan = ed->cur.pan; gain = ed->cur.gain > 0 ? ed->cur.gain : 1.0f; ens = ed->cur.ens;
    s = list[inst].slot;
    if (!ed->cur_designed) { /* keep current pan/gain/ens on designed pads */ }
    else { s.pan = pan; s.gain = gain; s.ens = ens; }
    if (s.gain <= 0.0f) s.gain = 1.0f;
    /* percussion family: reseed size/damp/strike from the preset then
       recompute through percLow like the firmware browser does */
    if (ed->phys_family == 3 && s.kind != 16 && s.kind != 17)
    {
        /* find perc preset index by name */
        int pi;
        char nn[80];
        ed_inst_norm(nn, (int)sizeof nn, list[inst].label);
        for (pi = 0; pi < PD_PERC_ITEM_COUNT; pi++)
        {
            char pn[80];
            ed_inst_norm(pn, (int)sizeof pn, PD_PERC_ITEMS[pi].name);
            if (strcmp(pn, nn) == 0) break;
        }
        if (pi < PD_PERC_ITEM_COUNT)
        {
            ed->phys_item = pi;
            ed_phys_perc_seed(ed);
            {
                int kind; float f, p1, p2;
                pd_perc_low(PD_PERC_ITEMS[pi].model, ed->phys_perc_size, ed->phys_perc_damp,
                            ed->phys_perc_strike, ed->phys_perc_material, &kind, &f, &p1, &p2);
                s.kind = (uint8_t)kind; s.freq = f; s.p1 = p1; s.p2 = p2;
            }
        }
    }
    ed->cur = s;
    ed_copy(ed->phys_draft_name, (int)sizeof ed->phys_draft_name, list[inst].label);
    ed->phys_draft_valid = 1;
    ed->phys_draft_inst = inst;
    if (commit)
    {
        ed_copy(ed->phys_name[ed->sel_pad], (int)sizeof ed->phys_name[ed->sel_pad], ed->phys_draft_name);
        pd_editor_push_cur(ed);
    }
}

static void ed_phys_apply_item(PdEditor *ed)
{
    ed_phys_apply_item_ex(ed, 1);
}

/* physical designer: (re)derive the pad design from the current preset.
   Drafts only (no commit) — see ed_phys_apply_item_ex. */
static void ed_phys_sync_design(PdEditor *ed)
{
    /* keep the edited geometry/cymbal when it already matches the family */
    int k = ed->cur.kind;
    int fam = ed->phys_family;
    if (ed->phys_registry >= 0)
    {
        int count;
        const PdInstEntry *list = ed_inst_list(&count);
        if (ed->phys_registry < count && !list[ed->phys_registry].is_heading &&
            list[ed->phys_registry].slot.kind == k)
            return;   /* already drafting this instrument */
    }
    if (fam == 1 && k == 17) return;
    if ((fam == 0 || fam == 2) && k == 16) return;
    if (fam == 3 && ed->cur_designed) return;
    ed_phys_apply_item_ex(ed, 0);
}

static int ed_dd_items(PdEditor *ed, const char **labels, float *values)
{
    /* returns count; labels/values point into static storage */
    static char buf[DD_MAX_ITEMS][64];
    static float vals[DD_MAX_ITEMS];
    int n = 0, i;
    switch (ed->dd_open)
    {
    case DD_PROGRAM:
        for (i = 0; i < pd_engine_program_count() && n < DD_MAX_ITEMS; i++, n++)
        {
            ed_copy(buf[n], 64, pd_engine_program_name(i));
            vals[n] = (float)i;
        }
        break;
    case DD_CATEGORY:
        for (i = 0; i < 3; i++, n++) { ed_copy(buf[n], 64, pd_patch_category_name(i)); vals[n] = (float)i; }
        break;
    case DD_COPYCAT:
    {
        static const char *const cats[4] = { "Same category", "Drum Kits", "Percussion", "Keys" };
        for (i = 0; i < 4 && n < DD_MAX_ITEMS; i++, n++)
        { ed_copy(buf[n], 64, cats[i]); vals[n] = (float)(i - 1); }
        break;
    }
    case DD_KIND:
        for (i = 0; i <= 17 && n < DD_MAX_ITEMS; i++)
        {
            if (i == 17 && ed->dialog != DLG_PHYS && ed->cur.kind != 17) continue;
            if (i == 0) { ed_copy(buf[n], 64, "Factory sound"); vals[n] = 0; n++; continue; }
            ed_copy(buf[n], 64, pd_editor_kind_spec(i)->name);
            vals[n] = (float)i;
            n++;
        }
        break;
    case DD_PADINST:
    {
        int count;
        const PdInstEntry *list = ed_inst_list(&count);
        for (i = 0; i < count && n < DD_MAX_ITEMS; i++, n++)
        {
            ed_copy(buf[n], 64, list[i].label);
            vals[n] = (float)i;
        }
        break;
    }
    case DD_MATERIAL:
        for (i = 0; i < pd_engine_geometry_material_count() && n < DD_MAX_ITEMS; i++, n++)
        { ed_copy(buf[n], 64, pd_engine_material_name(i)); vals[n] = (float)i; }
        break;
    case DD_SHAPE:
        for (i = 0; i < pd_engine_geometry_shape_count() && n < DD_MAX_ITEMS; i++, n++)
        { ed_copy(buf[n], 64, pd_engine_shape_name(i)); vals[n] = (float)i; }
        break;
    case DD_CYM_PROFILE:
        for (i = 0; i < pd_engine_cym_profile_count() && n < DD_MAX_ITEMS; i++, n++)
        { ed_copy(buf[n], 64, pd_engine_cym_profile_name(i)); vals[n] = (float)i; }
        break;
    case DD_CYM_MATERIAL:
        for (i = 0; i < pd_engine_cym_material_count() && n < DD_MAX_ITEMS; i++, n++)
        { ed_copy(buf[n], 64, pd_engine_cym_material_name(i)); vals[n] = (float)i; }
        break;
    case DD_MODAL_P1:
        for (i = 0; i < pd_engine_modal_preset_count() && n < DD_MAX_ITEMS; i++, n++)
        { ed_copy(buf[n], 64, pd_engine_modal_preset_name(i)); vals[n] = (float)i; }
        break;
    case DD_MEMB_P2:
        if (ed->cur.kind == 15)
        {
            /* cuica open/muted (draw shows the same pair) */
            ed_copy(buf[n], 64, "Muted"); vals[n] = 0.0f; n++;
            if (n < DD_MAX_ITEMS) { ed_copy(buf[n], 64, "Open"); vals[n] = 1.0f; n++; }
        }
        else
            for (i = 0; i < 12 && n < DD_MAX_ITEMS; i++, n++)
            { ed_copy(buf[n], 64, MEMB_NAMES[i]); vals[n] = (float)i; }
        break;
    case DD_CYM_P1:
        for (i = 0; i < pd_engine_cym_profile_count() && n < DD_MAX_ITEMS; i++, n++)
        { ed_copy(buf[n], 64, pd_engine_cym_profile_name(i)); vals[n] = (float)i; }
        break;
    case DD_PERC_MATERIAL:
    {
        static const char *const mats[4] = { "Gourd", "Wood", "Metal", "Clay" };
        for (i = 0; i < 4; i++, n++) { ed_copy(buf[n], 64, mats[i]); vals[n] = (float)i; }
        break;
    }
    default:
        break;
    }
    for (i = 0; i < n; i++) labels[i] = buf[i];
    if (values) memcpy(values, vals, sizeof(float) * (size_t)n);
    return n;
}

/* helpers used by pd_editor_draw.c */
int pd_editor_dd_count(PdEditor *ed)
{
    const char *labels[DD_MAX_ITEMS];
    return ed_dd_items(ed, labels, NULL);
}

const char *pd_editor_dd_label(PdEditor *ed, int idx)
{
    static char buf[64];
    const char *labels[DD_MAX_ITEMS];
    int n = ed_dd_items(ed, labels, NULL);
    if (idx < 0 || idx >= n) return "";
    ed_copy(buf, (int)sizeof buf, labels[idx]);
    return buf;
}

const char *pd_editor_inst_label(int idx)
{
    int count;
    const PdInstEntry *list = ed_inst_list(&count);
    if (idx < 0 || idx >= count) return "";
    return list[idx].label;
}

int pd_editor_dd_is_heading(PdEditor *ed, int idx)
{
    int count;
    const PdInstEntry *list;
    if (ed->dd_open == DD_PADINST)
    {
        list = ed_inst_list(&count);
        if (idx < 0 || idx >= count) return 0;
        return list[idx].is_heading;
    }
    return 0;
}

static void ed_dd_pick(PdEditor *ed, int idx)
{
    float vals[DD_MAX_ITEMS];
    const char *labels[DD_MAX_ITEMS];
    int n = ed_dd_items(ed, labels, vals);
    float v;
    if (idx < 0 || idx >= n) { ed->dd_open = DD_NONE; return; }
    v = vals[idx];
    switch (ed->dd_open)
    {
    case DD_PROGRAM: pd_editor_set_program(ed, (int)v); break;
    case DD_CATEGORY:
        pd_instance_set_patch_category(ed->inst, (int)v);
        pd_editor_sync_params(ed);
        break;
    case DD_KIND: ed_set_kind(ed, (int)v); break;
    case DD_PADINST:
    {
        int count;
        const PdInstEntry *list = ed_inst_list(&count);
        if (idx >= 0 && idx < count && !list[idx].is_heading)
        {
            /* Stage only: the pad changes when SET PAD is pressed. */
            ed->pending_inst = idx;
        }
        break;
    }
    case DD_COPYCAT:
        ed->copy_category = (int)v;
        break;
    case DD_MATERIAL:
        if (ed->cur.kind != 16)
        {
            /* promote like the geometry knobs: seed a geometry design
               (drafted physical preset if any, else defaults) first */
            if (ed->phys_registry >= 0) ed_phys_apply_item_ex(ed, 0);
            if (ed->cur.kind != 16)
            {
                ed->cur.kind = 16;
                ed->cur.geo = PD_GEO_PRESETS[1].geo;
            }
        }
        ed->cur.geo.material = (PDMaterial)(int)v; pd_editor_push_cur(ed); break;
    case DD_SHAPE:
        if (ed->cur.kind != 16)
        {
            if (ed->phys_registry >= 0) ed_phys_apply_item_ex(ed, 0);
            if (ed->cur.kind != 16)
            {
                ed->cur.kind = 16;
                ed->cur.geo = PD_GEO_PRESETS[1].geo;
            }
        }
        ed->cur.geo.shape = (PDShape)(int)v; pd_editor_push_cur(ed); break;
    case DD_CYM_PROFILE:
        if (ed->cur.kind != 17)
        {
            if (ed->phys_registry >= 0) ed_phys_apply_item_ex(ed, 0);
            if (ed->cur.kind != 17)
            {
                ed->cur.kind = 17;
                ed->cur.cym.profile = CYMBAL_PROFILE_CRASH;
                ed->cur.cym.material = CYM_MAT_B20;
                ed->cur.cym.diameter = 42; ed->cur.cym.thickness = 1.2f;
                ed->cur.cym.bell = 0.5f; ed->cur.cym.wash = 0.5f; ed->cur.cym.strike = 0.5f;
            }
        }
        ed->cur.cym.profile = (int)v; pd_editor_push_cur(ed); break;
    case DD_CYM_MATERIAL:
        if (ed->cur.kind != 17)
        {
            if (ed->phys_registry >= 0) ed_phys_apply_item_ex(ed, 0);
            if (ed->cur.kind != 17)
            {
                ed->cur.kind = 17;
                ed->cur.cym.profile = CYMBAL_PROFILE_CRASH;
                ed->cur.cym.material = CYM_MAT_B20;
                ed->cur.cym.diameter = 42; ed->cur.cym.thickness = 1.2f;
                ed->cur.cym.bell = 0.5f; ed->cur.cym.wash = 0.5f; ed->cur.cym.strike = 0.5f;
            }
        }
        ed->cur.cym.material = (int)v; pd_editor_push_cur(ed); break;
    case DD_MODAL_P1: pd_editor_field_set(ed, DF_P1, v); break;
    case DD_MEMB_P2: pd_editor_field_set(ed, DF_P2, v); break;
    case DD_CYM_P1: pd_editor_field_set(ed, DF_P1, v); break;
    case DD_PERC_MATERIAL:
        ed->phys_perc_material = (int)v;
        ed_phys_recompute_perc(ed);
        break;
    default: break;
    }
    ed->dd_open = DD_NONE;
    ed->dd_dragging = 0;
}

/* Knob hit test: cell rect centered cx, top = knob top, r = knob radius.
   Double-click resets (perc_dbl: reseed the physical preset instead of
   the field default, matching the old percussion slider behavior). */
static void ed_try_knob(PdEditor *ed, float lx, float ly, float cx, float top, float r, float cell_w,
                        int kind, int id, int perc_dbl)
{
    float cell_h = ed_knob_cell_h(r);
    if (!ed_in_rect(lx, ly, cx - cell_w * 0.5f, top, cell_w, cell_h)) return;
    {
        int dbl = (ed->last_click_id == 3000 + id + kind * 100 && ed->tick_count - ed->last_click_tick < 25);
        ed->last_click_id = 3000 + id + kind * 100;
        ed->last_click_tick = ed->tick_count;
        if (dbl)
        {
            if (perc_dbl)
                ed_phys_apply_item(ed);
            else if (kind == DRAG_SLIDER_PARAM)
            {
                const PdParamDef *d = pd_editor_param(id);
                if (d) ed_host_set(ed, id, d->def);
            }
            else
                pd_editor_field_set(ed, id, ed_field_default(id));
            return;
        }
    }
    ed->drag_kind = kind;
    ed->drag_id = id;
    ed->drag_knob = 1;
    ed->drag_start_ly = ly;
    ed->drag_start_t = ed_knob_start_t(ed, kind, id);
}

void pd_editor_mouse(PdEditor *ed, int px, int py, int button, int down)
{
    float lx, ly;
    if (!ed) return;
    lx = pd_editor_to_logical_x(ed, px);
    ly = pd_editor_to_logical_y(ed, py);
    ed->mouse_x = px;
    ed->mouse_y = py;
    pd_editor_sync_params(ed);

    if (!down)
    {
        ed->mouse_down = 0;
        ed->dd_dragging = 0;   /* scrollbar drag ends with the button */
        if (ed->pressed_pad >= 0)
        {
            ed_audition(ed, ed->pressed_pad, 0);
            ed->pressed_pad = -1;
        }
        if (ed->kb_pad >= 0)
        {
            ed_audition(ed, ed->kb_pad, 0);
            ed->kb_pad = -1;
        }
        ed->drag_kind = DRAG_NONE;
        ed->drag_knob = 0;
        return;
    }
    if (button != 1) return;
    ed->mouse_down = 1;
    ed->tick_count++;

    if (ed->fb_mode != FB_NONE)
    {
        float list_x = ED_FB_X + 16, list_y = ED_FB_Y + 120;
        float list_w = ED_FB_W - 32, row_h = 22.0f;
        int visible = (ED_FB_H - 58 - 120) / 22;
        if (ed_in_rect(lx, ly, ED_FB_X + ED_FB_W - 40, ED_FB_Y + 8, 32, 28)) { ed_fb_close(ed); return; }
        if (ed_in_rect(lx, ly, list_x, list_y, list_w, (float)visible * row_h))
        {
            int row = (int)((ly - list_y) / row_h) + ed->fb_scroll;
            if (row >= 0 && row < ed->fb_count)
            {
                PdDirEntry *e = &ed->fb_entries[row];
                int dbl = (ed->last_click_id == 5000 + row && ed->tick_count - ed->last_click_tick < 25);
                ed->last_click_id = 5000 + row;
                ed->last_click_tick = ed->tick_count;
                if (e->is_dir)
                {
                    char path[768];
                    if (strcmp(e->name, "..") == 0)
                    {
                        char *slash;
                        slash = strrchr(ed->fb_dir, '/');
                        {
                            char *bs = strrchr(ed->fb_dir, '\\');
                            if (bs && (!slash || bs > slash)) slash = bs;
                        }
                        if (slash && slash != ed->fb_dir) *slash = 0;
                        else if (slash) slash[1] = 0;
                        ed_fb_rebuild(ed);
                    }
                    else
                    {
                        ed_fb_join(path, (int)sizeof path, ed->fb_dir, e->name);
                        ed_copy(ed->fb_dir, (int)sizeof ed->fb_dir, path);
                        ed_fb_rebuild(ed);
                    }
                }
                else
                {
                    ed_copy(ed->fb_name, (int)sizeof ed->fb_name, e->name);
                    ed->fb_sel = row;
                    if (dbl && ed->fb_mode == FB_IMPORT) ed_fb_confirm(ed);
                }
            }
            return;
        }
        if (ed_in_rect(lx, ly, list_x, ED_FB_Y + 48, list_w, 26)) { ed_set_focus(ed, TF_FBDIR); return; }
        if (ed_in_rect(lx, ly, list_x, ED_FB_Y + 82, list_w, 26)) { ed_set_focus(ed, TF_FBFNAME); return; }
        if (ed_in_rect(lx, ly, ED_FB_X + ED_FB_W - 220, ED_FB_Y + ED_FB_H - 48, 100, 34)) { ed_fb_confirm(ed); return; }
        if (ed_in_rect(lx, ly, ED_FB_X + ED_FB_W - 110, ED_FB_Y + ED_FB_H - 48, 94, 34)) { ed_fb_close(ed); return; }
        return;
    }

    /* dropdown open: clicks go to the list, anywhere else closes it */
    if (ed->dd_open != DD_NONE)
    {
        int nrows = 0;
        const char *labels[DD_MAX_ITEMS];
        float vals[DD_MAX_ITEMS];
        extern void pd_editor_dd_geometry(PdEditor *ed, float *x, float *y, float *w, float *h, int *rows);
        float dx, dy, dw, dh;
        int rows;
        float sb_x0 = 0;
        nrows = ed_dd_items(ed, labels, vals);
        pd_editor_dd_geometry(ed, &dx, &dy, &dw, &dh, &rows);
        if (nrows > rows) sb_x0 = dx + dw - 14;
        /* scrollbar drag */
        if (nrows > rows && ed_in_rect(lx, ly, sb_x0, dy, 14, dh))
        {
            float t = (ly - dy) / (dh > 0 ? dh : 1);
            int maxs = nrows - rows;
            ed->dd_scroll = (int)(t * (float)maxs + 0.5f);
            ed->dd_dragging = 1;
            return;
        }
        if (ed->dd_dragging) { ed->dd_dragging = 0; return; }
        if (ed_in_rect(lx, ly, dx, dy, dw, dh))
        {
            int idx = ed->dd_scroll + (int)((ly - dy) / 24.0f);
            if (idx >= 0 && idx < nrows && !pd_editor_dd_is_heading(ed, idx)) ed_dd_pick(ed, idx);
            else if (idx >= 0 && idx < nrows) { /* heading: stay open */ }
            else ed->dd_open = DD_NONE;
            return;
        }
        ed->dd_open = DD_NONE;
        return;
    }

    /* dialogs */
    if (ed->dialog == DLG_COPY)
    {
        float dx = ED_CP_X, dy = ED_CP_Y;
        if (!ed_in_rect(lx, ly, dx, dy, ED_CP_W, ED_CP_H)) { ed->dialog = DLG_NONE; ed_set_focus(ed, TF_NONE); return; }
        if (ed_in_rect(lx, ly, dx + ED_CP_W - 44, dy + 8, 36, 28)) { ed->dialog = DLG_NONE; ed_set_focus(ed, TF_NONE); return; }
        if (ed_in_rect(lx, ly, dx + 110, dy + 52, 260, 28)) { ed_set_focus(ed, TF_COPYNAME); return; }
        if (ed_in_rect(lx, ly, dx + 110, dy + 92, 260, 28)) { ed->dd_open = DD_COPYCAT; ed->dd_scroll = 0; return; }
        if (ed_in_rect(lx, ly, dx + 110, dy + 132, 120, 32))
        {
            pd_instance_copy_preset(ed->inst, ed->copy_name_buf, ed->copy_category);
            pd_editor_sync_params(ed);
            ed_copy(ed->patch_name_buf, (int)sizeof ed->patch_name_buf, ed->patch.name);
            pd_editor_set_status(ed, "Preset copied");
            ed->dialog = DLG_NONE;
            ed_set_focus(ed, TF_NONE);
            return;
        }
        if (ed_in_rect(lx, ly, dx + 240, dy + 132, 120, 32)) { ed->dialog = DLG_NONE; ed_set_focus(ed, TF_NONE); return; }
        return;
    }

    if (ed->dialog == DLG_DRUM)
    {
        float dx = ED_DZ_X, dy = ED_DZ_Y;
        const KindSpec *ks = pd_editor_kind_spec(ed->cur.kind);
        float fy = dy + 146;
        if (!ed_in_rect(lx, ly, dx, dy, ED_DZ_W, ED_DZ_H)) { ed_close_dialog(ed); return; }
        /* close */
        if (ed_in_rect(lx, ly, dx + ED_DZ_W - 44, dy + 8, 36, 28)) { ed_close_dialog(ed); return; }
        /* pad title */
        if (ed_in_rect(lx, ly, dx + 140, dy + 50, 440, 28)) { ed_set_focus(ed, TF_PADTITLE); return; }
        /* kind dropdown */
        if (ed_in_rect(lx, ly, dx + 140, dy + 100, 440, 30)) { ed->dd_open = DD_KIND; ed->dd_scroll = 0; return; }
        /* fields: dropdown rows first (full width), then the knob grid */
        if (ks->p1mode == 2 && ed_in_rect(lx, ly, dx + 140, fy, 440, 28))
        { ed->dd_open = ed->cur.kind == 6 ? DD_CYM_P1 : DD_MODAL_P1; return; }
        if (ks->p1mode == 2) fy += 34;
        if (ks->p2mode == 2 && ed_in_rect(lx, ly, dx + 140, fy, 440, 28))
        { ed->dd_open = DD_MEMB_P2; return; }
        if (ks->p2mode == 2) fy += 34;
        {
            float grid_top = fy + 12;
            int ki = 0;
            float kcx, ktop;
            if (ks->freq_label[0])
            {
                ed_knob_grid_pos(dx + 16, grid_top, ED_DZ_KNOB_COLS, ED_DZ_KNOB_CELL_W, ED_DZ_KNOB_R, ki++, &kcx, &ktop);
                ed_try_knob(ed, lx, ly, kcx, ktop, ED_DZ_KNOB_R, ED_DZ_KNOB_CELL_W, DRAG_SLIDER_FIELD, DF_FREQ, 0);
                if (ed->drag_kind == DRAG_SLIDER_FIELD) return;
            }
            if (ks->p1mode == 1)
            {
                ed_knob_grid_pos(dx + 16, grid_top, ED_DZ_KNOB_COLS, ED_DZ_KNOB_CELL_W, ED_DZ_KNOB_R, ki++, &kcx, &ktop);
                ed_try_knob(ed, lx, ly, kcx, ktop, ED_DZ_KNOB_R, ED_DZ_KNOB_CELL_W, DRAG_SLIDER_FIELD, DF_P1, 0);
                if (ed->drag_kind == DRAG_SLIDER_FIELD) return;
            }
            if (ks->p2mode == 1)
            {
                ed_knob_grid_pos(dx + 16, grid_top, ED_DZ_KNOB_COLS, ED_DZ_KNOB_CELL_W, ED_DZ_KNOB_R, ki++, &kcx, &ktop);
                ed_try_knob(ed, lx, ly, kcx, ktop, ED_DZ_KNOB_R, ED_DZ_KNOB_CELL_W, DRAG_SLIDER_FIELD, DF_P2, 0);
                if (ed->drag_kind == DRAG_SLIDER_FIELD) return;
            }
            {
                static const int af[3] = { DF_PAN, DF_LEVEL, DF_ENS };
                int i;
                for (i = 0; i < 3; i++)
                {
                    ed_knob_grid_pos(dx + 16, grid_top, ED_DZ_KNOB_COLS, ED_DZ_KNOB_CELL_W, ED_DZ_KNOB_R, ki++, &kcx, &ktop);
                    ed_try_knob(ed, lx, ly, kcx, ktop, ED_DZ_KNOB_R, ED_DZ_KNOB_CELL_W, DRAG_SLIDER_FIELD, af[i], 0);
                    if (ed->drag_kind == DRAG_SLIDER_FIELD) return;
                }
            }
            fy = grid_top + (float)((ki + ED_DZ_KNOB_COLS - 1) / ED_DZ_KNOB_COLS) * ed_knob_grid_step(ED_DZ_KNOB_R);
        }
        /* geometry knobs when kind 16 (shape/material in Physical Designer) */
        if (ed->cur.kind == 16)
        {
            static const int gf[8] = { DF_GW, DF_GH, DF_GD, DF_WALL, DF_TENSION, DF_DAMP, DF_STRIKE, DF_WIRES };
            int i;
            fy += 30;
            for (i = 0; i < 8; i++)
            {
                float kcx, ktop;
                ed_knob_grid_pos(dx + 16, fy, ED_DZ_KNOB_COLS, ED_DZ_KNOB_CELL_W, ED_DZ_KNOB_R, i, &kcx, &ktop);
                ed_try_knob(ed, lx, ly, kcx, ktop, ED_DZ_KNOB_R, ED_DZ_KNOB_CELL_W, DRAG_SLIDER_FIELD, gf[i], 0);
                if (ed->drag_kind == DRAG_SLIDER_FIELD) return;
            }
            fy += 2.0f * ed_knob_grid_step(ED_DZ_KNOB_R);
        }
        /* actions row */
        fy += 16;
        if (ed_in_rect(lx, ly, dx + 16, fy, 110, 32))
        { ed_audition(ed, ed->sel_pad, 1); ed->pressed_pad = ed->sel_pad; return; }
        if (ed_in_rect(lx, ly, dx + 132, fy, 140, 32)) { ed_set_kind(ed, 0); return; }
        if (ed_in_rect(lx, ly, dx + 278, fy, 120, 32))
        {
            int pad, prog = (int)ed->params[PD_PAR_PROGRAM];
            PDDesignSlot empty;
            memset(&empty, 0, sizeof empty);
            for (pad = 0; pad < 16; pad++)
                pd_instance_design_set_slot(ed->inst, prog, pad, &empty);
            ed->cur.kind = 0;
            pd_editor_load_pad(ed, ed->sel_pad);
            pd_editor_set_status(ed, "All pads reset");
            return;
        }
        if (ed_in_rect(lx, ly, dx + 404, fy, 180, 32)) { ed_close_dialog(ed); return; }
        return;
    }

    if (ed->dialog == DLG_PHYS)
    {
        float dx = ED_PD_X, dy = ED_PD_Y;
        if (!ed_in_rect(lx, ly, dx, dy, ED_PD_W, ED_PD_H)) { ed_close_dialog(ed); return; }
        if (ed_in_rect(lx, ly, dx + ED_PD_W - 44, dy + 8, 36, 28)) { ed_close_dialog(ed); return; }
        /* category chips */
        {
            int ci;
            for (ci = 0; ci < 5; ci++)
            {
                float cx = dx + 16 + ci * 76;
                if (ed_in_rect(lx, ly, cx, dy + 58, 68, 26))
                {
                    if (ci == 4) { ed_close_dialog(ed); ed_open_dialog(ed, DLG_DRUM); return; }
                    ed->phys_family = ci;
                    /* keep the pad's instrument if it is in this category,
                       else draft the first instrument of the category */
                    {
                        int inst = pd_editor_pad_inst(ed, ed->sel_pad);
                        int cat = (ci == 1) ? 1 : (ci == 2) ? 2 : (ci == 3) ? 3 : 0;
                        if (inst >= 0 && strcmp(pd_editor_inst_category(inst),
                                                cat == 1 ? "Cymbals" : cat == 2 ? "Metals" :
                                                cat == 3 ? "Percussion" : "Drums") == 0)
                        {
                            ed->phys_registry = inst;
                        }
                        else
                        {
                            ed->phys_registry = pd_editor_inst_for_category(cat, 0);
                        }
                        if (ed->phys_registry >= 0)
                        {
                            /* phys_item = position within category */
                            int i2, pos = 0;
                            for (i2 = 0; i2 < ed->phys_registry; i2++)
                            {
                                const char *c2 = pd_editor_inst_category(i2);
                                if (c2 && strcmp(c2, pd_editor_inst_category(ed->phys_registry)) == 0)
                                    pos++;
                            }
                            ed->phys_item = pos;
                            ed->phys_scroll = pos > 7 ? pos - 7 : 0;
                        }
                    }
                    if (ci == 3) ed_phys_perc_seed(ed);
                    ed_phys_sync_design(ed);
                    return;
                }
            }
        }
        /* instrument list (registry, current category) */
        {
            int cat = (ed->phys_family == 1) ? 1 : (ed->phys_family == 2) ? 2 :
                      (ed->phys_family == 3) ? 3 : 0;
            float ly0 = dy + 92;
            int row = (int)((ly - ly0) / 30.0f);
            if (ed_in_rect(lx, ly, dx + 16, ly0, 240, 450) && row >= 0)
            {
                int nth = ed->phys_scroll + row;
                int inst = pd_editor_inst_for_category(cat, nth);
                if (inst >= 0)
                {
                    ed->phys_registry = inst;
                    ed->phys_item = nth;
                    ed_phys_apply_item(ed);
                }
                return;
            }
        }
        /* right-hand controls (scrolled column: title, fields, derived, mix) */
        {
            int fam = ed->phys_family;
            if (ed->phys_rscroll > ed_phys_max_scroll(fam)) ed->phys_rscroll = ed_phys_max_scroll(fam);
            if (ed->phys_rscroll < 0) ed->phys_rscroll = 0;
            float fy = dy + 92 - (float)ed->phys_rscroll;
            float top = dy + 92, bot = dy + ED_PD_H - 56;
            /* right-column scrollbar: click/drag to jump */
            if (lx >= dx + ED_PD_W - 20 && lx < dx + ED_PD_W - 6 && ly >= top && ly < bot)
            {
                float frac = (ly - top) / (bot - top);
                int mx = ed_phys_max_scroll(fam);
                ed->drag_kind = DRAG_PHYS_SCROLL;
                ed->phys_rscroll = (int)(frac * (float)mx + 0.5f);
                if (ed->phys_rscroll > mx) ed->phys_rscroll = mx;
                if (ed->phys_rscroll < 0) ed->phys_rscroll = 0;
                return;
            }
            /* pad title field */
            if (ed_in_rect(lx, ly, dx + 390, fy, 290, 28) && ly >= top && ly < bot) { ed_set_focus(ed, TF_PADTITLE); return; }
            fy += 32;
            if (fam == 0 || fam == 2)
            {
                static const int gf[8] = { DF_GW, DF_GH, DF_GD, DF_WALL, DF_TENSION, DF_DAMP, DF_STRIKE, DF_WIRES };
                int i;
                if (ed_in_rect(lx, ly, dx + 390, fy, 290, 28) && ly >= top && ly < bot) { ed->dd_open = DD_SHAPE; ed->dd_scroll = 0; return; }
                fy += 32;
                if (ed_in_rect(lx, ly, dx + 390, fy, 290, 28) && ly >= top && ly < bot) { ed->dd_open = DD_MATERIAL; ed->dd_scroll = 0; return; }
                fy += 32;
                {
                    float grid_top = fy + 12;
                    for (i = 0; i < 8; i++)
                    {
                        float kcx, ktop;
                        ed_knob_grid_pos(dx + 272, grid_top, ED_PHYS_KNOB_COLS, ED_PHYS_KNOB_CELL_W, ED_PHYS_KNOB_R, i, &kcx, &ktop);
                        if (ly >= top && ly < bot)
                        {
                            ed_try_knob(ed, lx, ly, kcx, ktop, ED_PHYS_KNOB_R, ED_PHYS_KNOB_CELL_W, DRAG_SLIDER_FIELD, gf[i], 0);
                            if (ed->drag_kind == DRAG_SLIDER_FIELD) return;
                        }
                    }
                    fy = grid_top + 2.0f * ed_knob_grid_step(ED_PHYS_KNOB_R);
                }
            }
            else if (fam == 1)
            {
                static const int cf[5] = { DF_CYMDIAM, DF_CYMTHICK, DF_CYMBELL, DF_CYMWASH, DF_CYMSTRIKE };
                int i;
                if (ed_in_rect(lx, ly, dx + 390, fy, 290, 28) && ly >= top && ly < bot) { ed->dd_open = DD_CYM_PROFILE; ed->dd_scroll = 0; return; }
                fy += 32;
                if (ed_in_rect(lx, ly, dx + 390, fy, 290, 28) && ly >= top && ly < bot) { ed->dd_open = DD_CYM_MATERIAL; ed->dd_scroll = 0; return; }
                fy += 32;
                {
                    float grid_top = fy + 12;
                    for (i = 0; i < 5; i++)
                    {
                        float kcx, ktop;
                        ed_knob_grid_pos(dx + 272, grid_top, ED_PHYS_KNOB_COLS, ED_PHYS_KNOB_CELL_W, ED_PHYS_KNOB_R, i, &kcx, &ktop);
                        if (ly >= top && ly < bot)
                        {
                            ed_try_knob(ed, lx, ly, kcx, ktop, ED_PHYS_KNOB_R, ED_PHYS_KNOB_CELL_W, DRAG_SLIDER_FIELD, cf[i], 0);
                            if (ed->drag_kind == DRAG_SLIDER_FIELD) return;
                        }
                    }
                    fy = grid_top + 2.0f * ed_knob_grid_step(ED_PHYS_KNOB_R);
                }
            }
            else
            {
                static const int pf[3] = { DF_PERCSIZE, DF_PERCDAMP, DF_PERCSTRIKE };
                int i;
                if (ed_in_rect(lx, ly, dx + 390, fy, 290, 28) && ly >= top && ly < bot) { ed->dd_open = DD_PERC_MATERIAL; ed->dd_scroll = 0; return; }
                fy += 32;
                /* percussion size/damping/strike map through percLow;
                   double-click reseeds the preset (perc_dbl) */
                {
                    float grid_top = fy + 12;
                    for (i = 0; i < 3; i++)
                    {
                        float kcx, ktop;
                        ed_knob_grid_pos(dx + 272, grid_top, ED_PHYS_KNOB_COLS, ED_PHYS_KNOB_CELL_W, ED_PHYS_KNOB_R, i, &kcx, &ktop);
                        if (ly >= top && ly < bot)
                        {
                            ed_try_knob(ed, lx, ly, kcx, ktop, ED_PHYS_KNOB_R, ED_PHYS_KNOB_CELL_W, DRAG_SLIDER_FIELD, pf[i], 1);
                            if (ed->drag_kind == DRAG_SLIDER_FIELD) return;
                        }
                    }
                    fy = grid_top + 1.0f * ed_knob_grid_step(ED_PHYS_KNOB_R);
                }
            }
            /* mix knobs (continue the same column, skipping the Derived
               block exactly as drawn: gap + label + lines + gap + label) */
            {
                static const int mf[3] = { DF_PAN, DF_LEVEL, DF_ENS };
                int i;
                float grid_top;
                fy += 6 + 18 + ((fam == 3) ? 34 : 74) + 4 + 18 + 44;
                grid_top = fy + 12;
                for (i = 0; i < 3; i++)
                {
                    float kcx, ktop;
                    ed_knob_grid_pos(dx + 272, grid_top, ED_PHYS_KNOB_COLS, ED_PHYS_KNOB_CELL_W, ED_PHYS_KNOB_R, i, &kcx, &ktop);
                    if (ly >= top && ly < bot)
                    {
                        ed_try_knob(ed, lx, ly, kcx, ktop, ED_PHYS_KNOB_R, ED_PHYS_KNOB_CELL_W, DRAG_SLIDER_FIELD, mf[i], 0);
                        if (ed->drag_kind == DRAG_SLIDER_FIELD) return;
                    }
                }
            }
        }
        /* actions */
        if (ed_in_rect(lx, ly, dx + 16, dy + ED_PD_H - 48, 110, 32))
        { ed_phys_sync_design(ed); pd_editor_push_cur(ed); ed_audition(ed, ed->sel_pad, 1); ed->pressed_pad = ed->sel_pad; return; }
        if (ed_in_rect(lx, ly, dx + 132, dy + ED_PD_H - 48, 150, 32))
        { ed_phys_apply_item(ed); ed->status_ticks = 120; ed_copy(ed->status, sizeof ed->status, "Reset to preset defaults"); return; }
        if (ed_in_rect(lx, ly, dx + 288, dy + ED_PD_H - 48, 150, 32)) { ed_set_kind(ed, 0); return; }
        if (ed_in_rect(lx, ly, dx + 444, dy + ED_PD_H - 48, 140, 32)) { ed_close_dialog(ed); ed_open_dialog(ed, DLG_DRUM); return; }
        if (ed_in_rect(lx, ly, dx + ED_PD_W - 100, dy + ED_PD_H - 48, 84, 32)) { ed_close_dialog(ed); return; }
        return;
    }

    /* text fields / header dropdowns */
    if (ed_in_rect(lx, ly, ED_HDR_NAME_X, ED_HDR_NAME_Y, ED_HDR_NAME_W, ED_HDR_NAME_H))
    { ed_commit_text(ed); ed_set_focus(ed, TF_PATCHNAME); return; }
    if (ed_in_rect(lx, ly, ED_PROG_X, ED_PROG_Y, ED_PROG_W, ED_PROG_H)) { ed->dd_open = DD_PROGRAM; ed->dd_scroll = 0; return; }
    if (ed_in_rect(lx, ly, ED_CAT_X, ED_CAT_Y, ED_CAT_W, ED_CAT_H)) { ed->dd_open = DD_CATEGORY; ed->dd_scroll = 0; return; }
    if (ed->focus != TF_NONE) ed_blur(ed);

    /* header buttons */
    if (ed_in_rect(lx, ly, ED_BTN_COPY_X, ED_BTN_Y, ED_BTN_COPY_W, ED_BTN_H))
    {
        /* open the Copy preset dialog, seeded with "<name> Copy" */
        char seed[PD_PATCH_NAME_MAX];
        snprintf(seed, sizeof seed, "%s Copy", ed->patch.name);
        ed_copy(ed->copy_name_buf, (int)sizeof ed->copy_name_buf, seed);
        ed->copy_category = ed->patch.category;
        ed->dialog = DLG_COPY;
        ed->dd_open = DD_NONE;
        /* Focus the name field straight away: the whole point of the
           dialog is naming the copy, so typing must work immediately. */
        ed_set_focus(ed, TF_COPYNAME);
        return;
    }
    if (ed_in_rect(lx, ly, ED_BTN_IMPORT_X, ED_BTN_IO_Y, ED_BTN_IMPORT_W, ED_BTN_H)) { ed_fb_open(ed, FB_IMPORT); return; }
    if (ed_in_rect(lx, ly, ED_BTN_EXPORT_X, ED_BTN_IO_Y, ED_BTN_EXPORT_W, ED_BTN_H)) { ed_fb_open(ed, FB_EXPORT_JSON); return; }
    if (ed_in_rect(lx, ly, ED_BTN_FW_X, ED_BTN_IO_Y, ED_BTN_FW_W, ED_BTN_H)) { ed_fb_open(ed, FB_EXPORT_BIN); return; }

    /* tabs */
    {
        int ti;
        for (ti = 0; ti < TAB_COUNT; ti++)
        {
            float tx = 12 + ti * (ED_TAB_W + 8);
            if (ed_in_rect(lx, ly, tx, ED_TAB_Y, ED_TAB_W, ED_TAB_H))
            {
                ed->tab = ti;
                if (ti == TAB_GM && !pd_engine_is_pad_program((int)ed->params[PD_PAR_PROGRAM]))
                    ed->tab = TAB_PADS;
                return;
            }
        }
    }

    if (ed->tab == TAB_PRESETS)
    {
        static const int ids[3][8] = { {0,1,2,-1,-1,-1,-1,-1}, {3,4,5,6,7,16,-1,-1}, {8,9,10,11,12,13,14,15} };
        float gy = ED_PRE_Y;
        int g, i;
        for (g = 0; g < 3; g++)
        {
            float bx = 12;
            float by = gy + 22;
            for (i = 0; i < 8; i++)
            {
                int id = ids[g][i];
                float bw;
                if (id < 0) break;
                bw = 60 + (float)ed_len(pd_engine_program_name(id)) * 7.0f;
                if (bx + bw > 868) { bx = 12; by += 38; }
                if (ed_in_rect(lx, ly, bx, by, bw, ED_PRE_BTN_H))
                {
                    pd_editor_set_program(ed, id);
                    return;
                }
                bx += bw + 8;
            }
            /* imported user presets in this category (blue buttons) */
            for (i = 0; i < ed->user_count; i++)
            {
                float bw, x0;
                if (ed->user_presets[i].category != g) continue;
                bw = 60 + (float)ed_len(ed->user_presets[i].name) * 7.0f + 24.0f;
                if (bx + bw > 868) { bx = 12; by += 38; }
                x0 = bx + bw - 24.0f;
                if (ed_in_rect(lx, ly, x0, by, 24, ED_PRE_BTN_H)) { pd_editor_user_remove(ed, i); return; }
                if (ed_in_rect(lx, ly, bx, by, bw - 24.0f, ED_PRE_BTN_H)) { pd_editor_user_apply(ed, i); return; }
                bx += bw + 8;
            }
            gy = by + 38;
        }
        return;
    }

    if (ed->tab == TAB_PADS)
    {
        int prog = (int)ed->params[PD_PAR_PROGRAM];
        if (pd_engine_is_pad_program(prog))
        {
            int pad = ed_hit_pad(lx, ly);
            if (pad >= 0)
            {
                if (pad != ed->sel_pad) pd_editor_load_pad(ed, pad);
                ed->pressed_pad = pad;
                ed_audition(ed, pad, 1);
                return;
            }
            /* toolbar */
            if (ed_in_rect(lx, ly, 12, ED_PADBAR_Y, 96, ED_PADBAR_H)) { ed_open_dialog(ed, DLG_DRUM); return; }
            if (ed_in_rect(lx, ly, 114, ED_PADBAR_Y, 110, ED_PADBAR_H)) { ed_open_dialog(ed, DLG_PHYS); return; }
            if (ed_in_rect(lx, ly, 230, ED_PADBAR_Y, 296, ED_PADBAR_H)) { ed->dd_open = DD_PADINST; ed->dd_scroll = 0; return; }
            if (ed_in_rect(lx, ly, 532, ED_PADBAR_Y, 150, ED_PADBAR_H))
            {
                /* SET PAD is the commit point for Available-instruments
                   picks (staged in pending_inst); with nothing staged it
                   commits the current design (fork-on-edit) as before. */
                if (ed->pending_inst >= 0)
                {
                    int count;
                    const PdInstEntry *list = ed_inst_list(&count);
                    int idx = ed->pending_inst;
                    ed->pending_inst = -1;
                    if (idx >= 0 && idx < count && !list[idx].is_heading)
                    {
                        ed->cur = list[idx].slot;
                        ed->phys_draft_inst = idx;
                        pd_editor_push_cur(ed);
                        if (list[idx].label[0])
                        {
                            char nm[64];
                            snprintf(nm, sizeof nm, "%s", list[idx].label);
                            pd_instance_set_pad_name(ed->inst, ed->sel_pad, nm);
                            ed_copy(ed->pad_title_buf, (int)sizeof ed->pad_title_buf, nm);
                            ed_copy(ed->pad_name_buf, (int)sizeof ed->pad_name_buf, nm);
                            pd_editor_sync_params(ed);
                        }
                    }
                }
                else
                {
                    pd_editor_push_cur(ed);
                }
                ed_audition(ed, ed->sel_pad, 1);
                ed->pressed_pad = ed->sel_pad;
                return;
            }
        }
        else
        {
            /* keyboard programs: two octaves from the root note */
            int root = pd_engine_root_note(prog);
            float kx0 = 12, ky0 = 212, kw = 856, kh = 140;
            float white_w;
            int k, wi = 0;
            static const int blackset[12] = { 0,1,0,1,0,0,1,0,1,0,1,0 };
            int whites = 0;
            for (k = 0; k <= 24; k++) if (!blackset[k % 12]) whites++;
            white_w = kw / (float)(whites > 0 ? whites : 1);
            for (k = 0; k <= 24; k++)
            {
                int is_black = blackset[k % 12];
                float bx, bw;
                if (!is_black)
                {
                    bx = kx0 + wi * white_w; bw = white_w;
                    if (ed_in_rect(lx, ly, bx, ky0, bw, kh))
                    {
                        ed->host.push_note(ed->host.ud, root + k, 110);
                        ed->kb_pad = root + k;
                        return;
                    }
                    wi++;
                }
                else
                {
                    bx = kx0 + wi * white_w - white_w * 0.32f; bw = white_w * 0.64f;
                    if (ed_in_rect(lx, ly, bx, ky0, bw, kh * 0.62f))
                    {
                        ed->host.push_note(ed->host.ud, root + k, 110);
                        ed->kb_pad = root + k;
                        return;
                    }
                }
            }
        }
        return;
    }

    if (ed->tab == TAB_GM)
    {
        int prog = (int)ed->params[PD_PAR_PROGRAM];
        float gly0 = ED_TAB_Y + ED_TAB_H + 36;   /* first GM pad row (208) */
        float pgy = ED_GM_Y + ED_GM_H + 10;
        if (ed_in_rect(lx, ly, 430, pgy, 90, 26))
        {
            ed->gm_scroll -= ED_GM_PAGE_ROWS;
            if (ed->gm_scroll < 0) ed->gm_scroll = 0;
            return;
        }
        if (ed_in_rect(lx, ly, 620, pgy, 90, 26))
        {
            ed->gm_scroll += ED_GM_PAGE_ROWS;
            if (ed->gm_scroll > 8) ed->gm_scroll = 8;
            return;
        }
        if (!pd_engine_is_pad_program(prog)) { ed->tab = TAB_PADS; return; }
        if (ed_in_rect(lx, ly, ED_GM_X, gly0, ED_GM_W, 4 * ED_GM_ROW_STEP - ED_GM_CELL_GAP))
        {
            int col = (int)((lx - ED_GM_X) / (ED_GM_CELL_W + ED_GM_CELL_GAP));
            int row = (int)((ly - gly0) / ED_GM_ROW_STEP) + ed->gm_scroll;
            int within = (int)fmodf(ly - gly0, (float)ED_GM_ROW_STEP);
            float cxoff = lx - ED_GM_X - col * (ED_GM_CELL_W + ED_GM_CELL_GAP);
            int note = 35 + col + row * ED_GM_COLS;
            if (col >= 0 && col < ED_GM_COLS && within < ED_GM_CELL_H && cxoff < ED_GM_CELL_W &&
                note >= 35 && note <= 81)
            {
                ed->host.push_note(ed->host.ud, note, 110);
                ed->gm_pressed_row = note;
                ed->pressed_pad = ed->sel_pad;
            }
        }
        return;
    }

    if (ed->tab == TAB_EFFECTS)
    {
        static const int cards[5][3] =
        {
            { PD_PAR_BRIGHTNESS, PD_PAR_DECAY, PD_PAR_HARDNESS },
            { PD_PAR_METALLIC, PD_PAR_BODY, PD_PAR_BODY_Q },
            { PD_PAR_HUMANIZE, PD_PAR_TUNE, PD_PAR_REVERB },
            { PD_PAR_SPACE, PD_PAR_WIDTH, PD_PAR_TRANSPOSE },
            { PD_PAR_OCTAVE, PD_PAR_MASTER, -1 }
        };
        int c, s;
        for (c = 0; c < 5; c++)
        {
            float cx = ED_FX_X + (c % 2) * (ED_FX_CARD_W + 24);
            float cy = ED_FX_Y + (c / 2) * (ED_FX_CARD_H + 10);
            if (c == 4) { cx = ED_FX_X; cy = ED_FX_Y + 2 * (ED_FX_CARD_H + 10); }
            for (s = 0; s < 3; s++)
            {
                int id = cards[c][s];
                float ccx = cx + ED_FX_KNOB_CX0 + (float)s * ED_FX_KNOB_CELL_W;
                float ctop = cy + ED_FX_KNOB_TOP;
                if (id < 0) break;
                if (id == PD_PAR_OCTAVE)
                {
                    float by = ctop + ED_FX_KNOB_R - 12.0f;
                    if (ed_in_rect(lx, ly, ccx - 32, by, 30, 24))
                    { ed_host_set(ed, PD_PAR_OCTAVE, pd_param_clamp(PD_PAR_OCTAVE, ed->params[PD_PAR_OCTAVE] - 1)); return; }
                    if (ed_in_rect(lx, ly, ccx + 2, by, 30, 24))
                    { ed_host_set(ed, PD_PAR_OCTAVE, pd_param_clamp(PD_PAR_OCTAVE, ed->params[PD_PAR_OCTAVE] + 1)); return; }
                    continue;
                }
                ed_try_knob(ed, lx, ly, ccx, ctop, ED_FX_KNOB_R, ED_FX_KNOB_CELL_W, DRAG_SLIDER_PARAM, id, 0);
                if (ed->drag_kind == DRAG_SLIDER_PARAM) return;
            }
        }
        return;
    }
}

void pd_editor_motion(PdEditor *ed, int px, int py)
{
    float lx;
    if (!ed) return;
    ed->mouse_x = px;
    ed->mouse_y = py;
    if (ed->drag_kind == DRAG_PHYS_SCROLL && ed->dialog == DLG_PHYS)
    {
        float ly2 = pd_editor_to_logical_y(ed, py);
        float top2 = ED_PD_Y + 92, bot2 = ED_PD_Y + ED_PD_H - 56;
        int mx = ed_phys_max_scroll(ed->phys_family);
        float frac = bot2 > top2 ? (ly2 - top2) / (bot2 - top2) : 0.0f;
        if (frac < 0.0f) frac = 0.0f;
        if (frac > 1.0f) frac = 1.0f;
        ed->phys_rscroll = (int)(frac * (float)mx + 0.5f);
        return;
    }
    if (ed->drag_knob &&
        (ed->drag_kind == DRAG_SLIDER_PARAM || ed->drag_kind == DRAG_SLIDER_FIELD))
    {
        ed_knob_drag_to(ed, pd_editor_to_logical_y(ed, py));
        (void)lx;
    }
}

void pd_editor_scroll(PdEditor *ed, int px, int py, int delta_lines)
{
    float lx, ly;
    if (!ed) return;
    lx = pd_editor_to_logical_x(ed, px);
    ly = pd_editor_to_logical_y(ed, py);
    if (ed->fb_mode != FB_NONE)
    {
        ed->fb_scroll -= delta_lines;
        if (ed->fb_scroll < 0) ed->fb_scroll = 0;
        {
            int visible = (ED_FB_H - 58 - 120) / 22;
            int maxs = ed->fb_count - visible;
            if (maxs < 0) maxs = 0;
            if (ed->fb_scroll > maxs) ed->fb_scroll = maxs;
        }
        return;
    }
    if (ed->dialog == DLG_PHYS && ed_in_rect(lx, ly, ED_PD_X + 16, ED_PD_Y + 92, 240, 450))
    {
        int cat = (ed->phys_family == 1) ? 1 : (ed->phys_family == 2) ? 2 :
                  (ed->phys_family == 3) ? 3 : 0;
        int count = pd_editor_inst_category_count(cat);
        ed->phys_scroll -= delta_lines;
        if (ed->phys_scroll < 0) ed->phys_scroll = 0;
        if (ed->phys_scroll > count - 15) ed->phys_scroll = count - 15 > 0 ? count - 15 : 0;
        return;
    }
    if (ed->dialog == DLG_PHYS && ed_in_rect(lx, ly, ED_PD_X + 262, ED_PD_Y + 86, ED_PD_W - 270, ED_PD_H - 142))
    {
        ed->phys_rscroll -= delta_lines * 34;
        if (ed->phys_rscroll < 0) ed->phys_rscroll = 0;
        if (ed->phys_rscroll > ed_phys_max_scroll(ed->phys_family)) ed->phys_rscroll = ed_phys_max_scroll(ed->phys_family);
        return;
    }
    if (ed->dd_open != DD_NONE)
    {
        ed->dd_scroll -= delta_lines * 3;
        if (ed->dd_scroll < 0) ed->dd_scroll = 0;
        return;
    }
    if (ed->tab == TAB_GM && ed_in_rect(lx, ly, ED_GM_X, ED_TAB_Y + ED_TAB_H + 36, ED_GM_W, 4 * ED_GM_ROW_STEP - ED_GM_CELL_GAP))
    {
        /* 47 notes in 4 columns = 12 rows; 4 visible => scroll 0..8 */
        ed->gm_scroll -= delta_lines;
        if (ed->gm_scroll < 0) ed->gm_scroll = 0;
        if (ed->gm_scroll > 8) ed->gm_scroll = 8;
    }
    if (ed->dd_open != DD_NONE)
    {
        /* dropdown lists are short; ignore scroll */
    }
}

/* Printable keys while a text field is focused are characters, never
   pad/keyboard playing: backends deliver them via pd_editor_char.
   Returning early here prevents raw VK/keysym codes (e.g. 'A'=65,
   lowercased to 'a') from falling through to the pad-play matcher
   below, which turned letters into digits ("1234qwerasdfzxcv"). */
static int ed_is_printable_key(int code)
{
    return (code >= 32 && code < 127 && code != 127);
}

void pd_editor_key(PdEditor *ed, int code, int down)
{
    if (!ed) return;
    if (ed->focus != TF_NONE && ed_is_printable_key(code)) return;
    if (code >= 'A' && code <= 'Z') code += 32;
    if (ed->focus != TF_NONE)
    {
        if (!down) return;
        if (code == 27)
        {
            if (ed->focus == TF_PATCHNAME) ed_copy(ed->patch_name_buf, (int)sizeof ed->patch_name_buf, ed->patch.name);
            if (ed->focus == TF_PADNAME || ed->focus == TF_PADTITLE)
            {
                ed_copy(ed->pad_name_buf, (int)sizeof ed->pad_name_buf, ed->patch.padNames[ed->sel_pad]);
                ed_copy(ed->pad_title_buf, (int)sizeof ed->pad_title_buf, ed->patch.padNames[ed->sel_pad]);
            }
            if (ed->fb_mode != FB_NONE) ed_fb_close(ed);
            ed_set_focus(ed, TF_NONE);
            return;
        }
        if (code == 13 || code == 10)
        {
            if (ed->fb_mode != FB_NONE && (ed->focus == TF_FBDIR || ed->focus == TF_FBFNAME))
            {
                if (ed->focus == TF_FBDIR) ed_fb_rebuild(ed);
                else ed_fb_confirm(ed);
            }
            else ed_blur(ed);
            return;
        }
        if (code == 8)
        {
            int max = 0;
            char *buf = ed_focus_buf(ed, &max);
            if (buf)
            {
                int n = ed_len(buf);
                if (n > 0) buf[n - 1] = 0;
                if (ed->focus == TF_FBDIR) ed_fb_rebuild(ed);
                /* live-commit deletions too */
                if (ed->focus == TF_PATCHNAME)
                {
                    pd_instance_set_patch_name(ed->inst, ed->patch_name_buf);
                    ed_user_capture(ed);
                }
                else if (ed->focus == TF_PADNAME || ed->focus == TF_PADTITLE)
                    pd_instance_set_pad_name(ed->inst, ed->sel_pad, ed->pad_title_buf);
            }
            return;
        }
        return;
    }
    if (code == PD_KEY_DELETE && down && ed->tab == TAB_PRESETS && ed->user_active >= 0)
    {
        pd_editor_user_remove(ed, ed->user_active);
        return;
    }
    if (code == 27 && down)
    {
        if (ed->dialog != DLG_NONE) { ed_close_dialog(ed); return; }
        if (ed->fb_mode != FB_NONE) { ed_fb_close(ed); return; }
        if (ed->dd_open != DD_NONE) { ed->dd_open = DD_NONE; return; }
        return;
    }
    if (ed->fb_mode != FB_NONE || ed->dialog != DLG_NONE) return;
    {
        static const char rows[] = "1234qwerasdfzxcv";
        int i, prog = (int)ed->params[PD_PAR_PROGRAM];
        if (pd_engine_is_pad_program(prog))
        {
            for (i = 0; i < 16; i++)
            {
                if (rows[i] == code)
                {
                    if (down)
                    {
                        pd_editor_sync_params(ed);
                        if (i != ed->sel_pad) pd_editor_load_pad(ed, i);
                        ed_audition(ed, i, 1);
                    }
                    else ed_audition(ed, i, 0);
                    return;
                }
            }
        }
        else
        {
            static const char pkeys[] = "awsedftgyhujkolp;";
            int root = pd_engine_root_note(prog);
            for (i = 0; i < (int)sizeof pkeys - 1 && i <= 24; i++)
            {
                if (pkeys[i] == code)
                {
                    if (down) ed->host.push_note(ed->host.ud, root + i, 110);
                    else ed->host.push_note(ed->host.ud, root + i, 0);
                    return;
                }
            }
        }
    }
    if (code == 32 && down)
    {
        int i;
        if (ed->host.all_notes_off) ed->host.all_notes_off(ed->host.ud);
        else for (i = 0; i < 16; i++) ed_audition(ed, i, 0);
    }
}

void pd_editor_char(PdEditor *ed, int unicode)
{
    int max = 0;
    char *buf;
    if (!ed || ed->focus == TF_NONE) return;
    buf = ed_focus_buf(ed, &max);
    if (!buf || max < 2) return;
    if (unicode >= 32 && unicode < 128)
    {
        int n = ed_len(buf);
        int lim = ed->focus == TF_PATCHNAME ? 47 : ed->focus == TF_PADNAME ? 23 :
                  ed->focus == TF_PADTITLE ? 23 : max - 1;
        if (n < lim && n + 1 < max) { buf[n] = (char)unicode; buf[n + 1] = 0; }
    }
    else if (unicode >= 128 && unicode < 0x800)
    {
        int n = ed_len(buf);
        if (n + 2 < max)
        {
            buf[n] = (char)(0xC0 | (unicode >> 6));
            buf[n + 1] = (char)(0x80 | (unicode & 63));
            buf[n + 2] = 0;
        }
    }
    /* Commit preset/pad names live on every keystroke (like the
       firmware's change listeners), so a programme switch or window
       close can never silently discard an edit. */
    if (ed->focus == TF_PATCHNAME)
        pd_instance_set_patch_name(ed->inst, ed->patch_name_buf);
    else if (ed->focus == TF_PADNAME || ed->focus == TF_PADTITLE)
        pd_instance_set_pad_name(ed->inst, ed->sel_pad, ed->pad_title_buf);
}

int pd_editor_has_text_focus(PdEditor *ed)
{
    return ed && ed->focus != TF_NONE;
}

/* Steinberg VirtualKeyCodes (pluginterfaces/base/keycodes.h) and the
   Windows VK fallbacks some hosts send instead. See pd_editor.h. */
int pd_editor_map_vst3_key(int key_char, int key_code, int *is_char)
{
    int dummy;
    if (!is_char) is_char = &dummy;
    *is_char = 0;

    /* unicode character path (host already applied shift/layout) */
    if (key_char == 8) return 8;
    if (key_char == 9) return 9;
    if (key_char == 13 || key_char == 10) return 13;
    if (key_char == 27) return 27;
    if (key_char == 127) return 8;              /* DEL char = Backspace on macOS-style hosts */
    if (key_char >= 32 && key_char < 0x800) { *is_char = 1; return key_char; }

    /* Steinberg ASCII virtual codes: '0'-'9','A'-'Z' at 128 + (c-'0').
       These are unshifted key identities (no shift/layout applied), so
       they are NOT characters: return them as plain keys and let the
       editor match them (pad playing), never insert them as text. */
    if (key_code >= 128)
    {
        int c = key_code - 128 + '0';
        if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z')) return c;
        return -1;
    }

    /* Steinberg VirtualKeyCodes */
    switch (key_code)
    {
    case 1: return 8;                            /* KEY_BACK */
    case 2: return 9;                            /* KEY_TAB */
    case 4: case 19: return 13;                  /* KEY_RETURN / KEY_ENTER */
    case 6: return 27;                           /* KEY_ESCAPE */
    case 7: *is_char = 1; return 32;             /* KEY_SPACE */
    case 8: return PD_KEY_PAGEDOWN;              /* KEY_NEXT */
    case 9: return PD_KEY_END;                   /* KEY_END */
    case 10: return PD_KEY_HOME;                 /* KEY_HOME */
    case 11: return PD_KEY_LEFT;
    case 12: return PD_KEY_UP;
    case 13: return PD_KEY_RIGHT;
    case 14: return PD_KEY_DOWN;
    case 15: return PD_KEY_PAGEUP;
    case 16: return PD_KEY_PAGEDOWN;
    case 22: return PD_KEY_DELETE;               /* KEY_DELETE */
    default: break;
    }

    /* Raw Windows VK fallback (key_char==0 only): letters/digits and
       the usual editing keys, for hosts that pass VK codes through. */
    if (key_char == 0)
    {
        if ((key_code >= '0' && key_code <= '9') || (key_code >= 'A' && key_code <= 'Z'))
        {
            /* raw VK identity without shift state: not a character */
            return key_code;
        }
        switch (key_code)
        {
        case 8: return 8;                        /* VK_BACK */
        case 9: return 9;                        /* VK_TAB */
        case 13: return 13;                      /* VK_RETURN */
        case 27: return 27;                      /* VK_ESCAPE */
        case 32: *is_char = 1; return 32;        /* VK_SPACE */
        case 33: return PD_KEY_PAGEUP;           /* VK_PRIOR */
        case 34: return PD_KEY_PAGEDOWN;         /* VK_NEXT */
        case 35: return PD_KEY_END;
        case 36: return PD_KEY_HOME;
        case 37: return PD_KEY_LEFT;
        case 38: return PD_KEY_UP;
        case 39: return PD_KEY_RIGHT;
        case 40: return PD_KEY_DOWN;
        case 46: return PD_KEY_DELETE;          /* VK_DELETE */
        default: break;
        }
    }
    return -1;
}

int pd_editor_tick(PdEditor *ed)
{
    int i, need = 0;
    if (!ed) return 0;
    ed->tick_count++;
    /* incoming MIDI (host notes): flash the pad it plays */
    {
        unsigned cur = pd_instance_noteon_count(ed->inst);
        unsigned seq;
        for (seq = ed->midi_seen + 1; seq <= cur; seq++)
        {
            int note = -1, pad = -1, fp;
            if (!pd_instance_noteon_get(ed->inst, seq, &note, &pad)) continue;
            fp = ed_midi_flash_pad(ed, note, pad);
            if (fp >= 0 && fp < 16)
            {
                ed->flash[fp] = 12;
                need = 1;
            }
        }
        ed->midi_seen = cur;
    }
    for (i = 0; i < 16; i++)
        if (ed->flash[i] > 0) { ed->flash[i]--; need = 1; }
    if (ed->focus != TF_NONE && (ed->tick_count % 16) == 0) need = 1;
    if (ed->status_ticks > 0) { ed->status_ticks--; need = 1; }
    return need;
}
