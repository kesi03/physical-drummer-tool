/*
 * pd_editor.c - editor state, hit-testing and input handling.
 * Drawing lives in pd_editor_draw.c.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pd_editor_internal.h"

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

const PdParamDef *pd_editor_param(PdEditor *ed, int id)
{
    (void)ed;
    if (id < 0 || id >= PD_PAR_COUNT) return NULL;
    return &pd_param_defs()[id];
}

void pd_editor_sync_params(PdEditor *ed)
{
    PDPatch cap;
    pd_instance_get_params(ed->inst, ed->params);
    if (pd_instance_capture_patch(ed->inst, &cap) == 0) ed->patch = cap;
}

/* ---- designer slot ---------------------------------------------------------- */

void pd_editor_load_pad(PdEditor *ed, int pad)
{
    int prog = (int)ed->params[PD_PAR_PROGRAM];
    PDDesignSlot ds;
    ed->sel_pad = pad;
    memset(&ds, 0, sizeof ds);
    ed->cur_designed = pd_instance_design_get_slot(ed->inst, prog, pad, &ds);
    if (ed->cur_designed)
    {
        ed->cur = ds;
    }
    else
    {
        PDDesignSlot fs;
        memset(&fs, 0, sizeof fs);
        if (pd_engine_factory_pad(prog, pad, &fs)) ed->cur = fs;
        else ed->cur = ds;
        ed->cur.kind = 0;
    }
    ed_copy(ed->pad_name_buf, (int)sizeof ed->pad_name_buf, ed->patch.padNames[pad]);
}

static void ed_host_set(PdEditor *ed, int id, float v)
{
    if (ed->host.set_param) ed->host.set_param(ed->host.ud, id, v);
}

void pd_editor_push_cur(PdEditor *ed)
{
    int prog = (int)ed->params[PD_PAR_PROGRAM];
    pd_instance_design_set_slot(ed->inst, prog, ed->sel_pad, &ed->cur);
    ed->cur_designed = ed->cur.kind != 0;
    /* mirror the staging params the firmware editor uses, so host-side
       generic editors and automation see the same editing session */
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
}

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
    default: return 0.0f;
    }
}

void pd_editor_field_range_for_draw(PdEditor *ed, int field, float *mn, float *mx);

void pd_editor_field_set(PdEditor *ed, int field, float v)
{
    float mn, mx;
    pd_editor_field_range_for_draw(ed, field, &mn, &mx);
    v = ed_clampf(v, mn, mx);
    /* editing a factory pad turns its factory instrument into a design */
    if (!ed->cur_designed && ed->cur.kind == 0)
    {
        int prog = (int)ed->params[PD_PAR_PROGRAM];
        PDDesignSlot fs;
        memset(&fs, 0, sizeof fs);
        if (pd_engine_factory_pad(prog, ed->sel_pad, &fs) && fs.kind)
            ed->cur.kind = fs.kind;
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
    default: break;
    }
    pd_editor_push_cur(ed);
}

/* Kind-specific P1/P2 behaviour (table in pd_editor_internal.h). */

static const KindSpec KIND_SPECS[18] =
{
    /* 0 factory */ { 0,0, 0,0, 0,0, 1, "Factory instrument. Edit to make your own design." },
    /* 1 kick    */ { 0,4, 0.05f,2, 1,1, 1, "Kick: freq base Hz, P1 pitch sweep, P2 decay s." },
    /* 2 snare   */ { 0,0, 0.03f,1.5f, 0,1, 1, "Snare: freq body Hz, P2 decay s." },
    /* 3 clap    */ { 0,0, 0,0, 0,0, 0, "Hand clap: bursts and tail." },
    /* 4 hatc    */ { 0,0, 0,0, 0,0, 0, "Closed hi-hat." },
    /* 5 hato    */ { 0,0, 0,0, 0,0, 0, "Open hi-hat." },
    /* 6 cymbal  */ { 0,5, 0,0, 2,0, 0, "Cymbal: P1 cymbal type." },
    /* 7 skin    */ { 0.02f,2, 0,1, 1,1, 1, "Drum skin: P1 ring time s, P2 brightness." },
    /* 8 wood    */ { 0.02f,2, 0,1, 1,1, 1, "Wood: P1 ring time s, P2 brightness." },
    /* 9 metal   */ { 0,14, 0.05f,2, 2,1, 1, "Metal/bar: P1 modal preset, P2 decay x (0 = 1)." },
    /* 10 shaker */ { 0.02f,1, 0,1.5f, 1,1, 1, "Shaker: freq centre Hz, P1 decay s, P2 level." },
    /* 11 bar    */ { 0,0, 0,0, 0,0, 0, "Keyboard bar: pitch follows the note played." },
    /* 12 memb   */ { 0.02f,3.5f, 0,11, 1,2, 1, "Membrane: P1 decay s, P2 membrane variant." },
    /* 13 guiro  */ { 0,24, 0.005f,0.05f, 1,1, 1, "Guiro: freq band Hz, P1 ticks, P2 tick period s." },
    /* 14 whistle*/ { 0.02f,1, 0,0, 1,0, 1, "Whistle: freq Hz, P1 length s." },
    /* 15 cuica  */ { 0.05f,1, 0,1, 1,2, 1, "Cuica: freq Hz, P1 length s, P2 mute/open." },
    /* 16 geom   */ { 0,0, 0,0, 0,0, 0, "Geometry drum: size, tension, damping and material below." },
    /* 17 geomcym*/ { 0,0, 0,0, 0,0, 0, "Physical cymbal: diameter, alloy, bell and wash below." },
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

const char *pd_editor_stepper_name(int kind, int p1_or_p2, float value)
{
    int v = (int)(value + 0.5f);
    if (p1_or_p2 == 1)
    {
        if (kind == 9) return pd_engine_modal_preset_name(v);
        if (kind == 6) return pd_engine_cym_profile_name(v);
    }
    if (p1_or_p2 == 2)
    {
        if (kind == 12) return (v >= 0 && v < 12) ? MEMB_NAMES[v] : "";
        if (kind == 15) return v ? "Open" : "Muted";
    }
    return "";
}

/* ---- lifecycle --------------------------------------------------------------- */

PdEditor *pd_editor_create(PdInstance *inst, const PdEditorHost *host)
{
    PdEditor *ed = (PdEditor *)calloc(1, sizeof *ed);
    const char *home;
    if (!ed) return NULL;
    ed->inst = inst;
    if (host) ed->host = *host;
    ed->fb_w = ED_W;
    ed->fb_h = ED_H;
    ed->sel_pad = 0;
    ed->pressed_pad = -1;
    pd_editor_sync_params(ed);
    ed_copy(ed->patch_name_buf, (int)sizeof ed->patch_name_buf, ed->patch.name);
    pd_editor_load_pad(ed, 0);
    home = getenv("HOME");
    if (!home || !home[0]) home = getenv("USERPROFILE");
    ed_copy(ed->fb_dir, (int)sizeof ed->fb_dir, home && home[0] ? home : ".");
    return ed;
}

void pd_editor_destroy(PdEditor *ed)
{
    if (!ed) return;
    free(ed->fb_entries);
    free(ed);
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
    pd_editor_sync_params(ed);
    if (ed->focus != TF_PATCHNAME)
        ed_copy(ed->patch_name_buf, (int)sizeof ed->patch_name_buf, ed->patch.name);
    pd_editor_load_pad(ed, ed->sel_pad);
}

/* ---- text fields --------------------------------------------------------------- */

static char *ed_focus_buf(PdEditor *ed, int *max)
{
    switch (ed->focus)
    {
    case TF_PATCHNAME: *max = (int)sizeof ed->patch_name_buf; return ed->patch_name_buf;
    case TF_PADNAME: *max = (int)sizeof ed->pad_name_buf; return ed->pad_name_buf;
    case TF_FBDIR: *max = (int)sizeof ed->fb_dir; return ed->fb_dir;
    case TF_FBFNAME: *max = (int)sizeof ed->fb_name; return ed->fb_name;
    default: *max = 0; return NULL;
    }
}

static void ed_commit_text(PdEditor *ed)
{
    if (ed->focus == TF_PATCHNAME)
        pd_instance_set_patch_name(ed->inst, ed->patch_name_buf);
    else if (ed->focus == TF_PADNAME)
        pd_instance_set_pad_name(ed->inst, ed->sel_pad, ed->pad_name_buf);
}

static void ed_blur(PdEditor *ed)
{
    ed_commit_text(ed);
    ed->focus = TF_NONE;
    pd_editor_sync_params(ed);
}

/* ---- file browser -------------------------------------------------------------- */

static void ed_fb_rebuild(PdEditor *ed)
{
    ed->fb_count = 0;
    ed->fb_scroll = 0;
    ed->fb_sel = -1;
    /* parent directory pseudo-entry */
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
                    if (nl < 3 || stricmp(nm + nl - 3, ".pd") != 0) continue;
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
    /* insertion sort: directories first, then alphabetical */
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
        ed->focus = TF_FBFNAME;
    }
    else
    {
        ed->focus = TF_NONE;
    }
    ed_fb_rebuild(ed);
}

static void ed_fb_close(PdEditor *ed)
{
    ed->fb_mode = FB_NONE;
    if (ed->focus == TF_FBDIR || ed->focus == TF_FBFNAME) ed->focus = TF_NONE;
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
            pd_instance_apply_patch(ed->inst, &p);
            ed->focus = TF_NONE;
            pd_editor_refresh(ed);
            /* keep the loaded pad selection sensible */
            pd_editor_load_pad(ed, ed->sel_pad);
            {
                char msg[160];
                snprintf(msg, sizeof msg, "Imported %s", p.name);
                pd_editor_set_status(ed, msg);
            }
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
            /* append .pd if the user typed a bare name */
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

/* ---- program / pad helpers ------------------------------------------------------ */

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
}

static void ed_step_program(PdEditor *ed, int delta)
{
    int prog = (int)ed->params[PD_PAR_PROGRAM] + delta;
    if (prog < 0) prog = pd_engine_program_count() - 1;
    if (prog >= pd_engine_program_count()) prog = 0;
    ed_host_set(ed, PD_PAR_PROGRAM, (float)prog);
    pd_editor_sync_params(ed);
    pd_editor_load_pad(ed, ed->sel_pad);
}

static void ed_set_kind(PdEditor *ed, int kind)
{
    int prog = (int)ed->params[PD_PAR_PROGRAM];
    if (kind < 0) kind = 0;
    if (kind > 17) kind = 17;
    if (kind == 0)
    {
        PDDesignSlot fs;
        memset(&fs, 0, sizeof fs);
        if (pd_engine_factory_pad(prog, ed->sel_pad, &fs)) ed->cur = fs;
        ed->cur.kind = 0;
    }
    else
    {
        int was = ed->cur.kind;
        ed->cur.kind = kind;
        if (kind == 16 && (was != 16 || ed->cur.geo.width <= 0.0f))
        {
            ed->cur.geo.width = 35; ed->cur.geo.height = 30; ed->cur.geo.depth = 28;
            ed->cur.geo.wallThickness = 8; ed->cur.geo.tension = 0.6f;
            ed->cur.geo.damping = 0.4f; ed->cur.geo.strikePos = 0.5f; ed->cur.geo.wires = 0.2f;
            ed->cur.geo.material = MATERIAL_MAPLE; ed->cur.geo.shape = SHAPE_CYLINDER;
        }
        if (kind == 17 && (was != 17 || ed->cur.cym.diameter <= 0.0f))
        {
            ed->cur.cym.profile = CYMBAL_PROFILE_CRASH; ed->cur.cym.material = CYM_MAT_B20;
            ed->cur.cym.diameter = 42; ed->cur.cym.thickness = 1.2f;
            ed->cur.cym.bell = 0.4f; ed->cur.cym.wash = 0.5f; ed->cur.cym.strike = 0.6f;
        }
        if (ed->cur.freq <= 0.0f) ed->cur.freq = 440.0f;
        if (ed->cur.gain <= 0.0f) ed->cur.gain = 1.0f;
    }
    pd_editor_push_cur(ed);
}

/* ---- slider value mapping -------------------------------------------------------- */

static float ed_slider_value(float x, float x0, float x1, float mn, float mx, int log_scale)
{
    float t = ed_clampf((x - x0) / (x1 - x0 > 0 ? x1 - x0 : 1.0f), 0.0f, 1.0f);
    if (log_scale) return (float)exp(log((double)mn) + t * (log((double)mx) - log((double)mn)));
    return mn + t * (mx - mn);
}

static int ed_field_log(int field)
{
    return field == DF_FREQ || field == DF_P1 || field == DF_GW || field == DF_GH || field == DF_GD;
}

void pd_editor_field_range_for_draw(PdEditor *ed, int field, float *mn, float *mx)
{
    const KindSpec *ks = pd_editor_kind_spec(ed->cur.kind);
    *mn = 0; *mx = 1;
    switch (field)
    {
    case DF_FREQ: *mn = 20; *mx = 12000; break;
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
    default: return 0.0f;
    }
}

/* ---- events ----------------------------------------------------------------------- */

static int ed_hit_pad(PdEditor *ed, float x, float y)
{
    int col, row;
    float gx = x - ED_PADS_X0, gy = y - ED_PADS_Y0;
    if (gx < 0 || gy < 0) return -1;
    col = (int)(gx / (ED_PAD_W + ED_PAD_GAP));
    row = (int)(gy / (ED_PAD_H + ED_PAD_GAP));
    if (col < 0 || col > 3 || row < 0 || row > 3) return -1;
    if (ed_in_rect(x, y, ED_PADS_X0 + col * (ED_PAD_W + ED_PAD_GAP),
                   ED_PADS_Y0 + row * (ED_PAD_H + ED_PAD_GAP), ED_PAD_W, ED_PAD_H))
        return row * 4 + col;
    return -1;
}

static void ed_slider_drag_to(PdEditor *ed, float lx)
{
    float mn, mx;
    if (ed->drag_kind == DRAG_SLIDER_PARAM)
    {
        const PdParamDef *d = pd_editor_param(ed, ed->drag_id);
        float v;
        if (!d) return;
        v = ed_slider_value(lx, ed->drag_track_x0, ed->drag_track_x1, d->min, d->max, 0);
        ed_host_set(ed, ed->drag_id, pd_param_clamp(ed->drag_id, v));
        ed->params[ed->drag_id] = pd_param_clamp(ed->drag_id, v);
    }
    else if (ed->drag_kind == DRAG_SLIDER_FIELD)
    {
        float v;
        pd_editor_field_range_for_draw(ed, ed->drag_id, &mn, &mx);
        v = ed_slider_value(lx, ed->drag_track_x0, ed->drag_track_x1, mn, mx, ed_field_log(ed->drag_id));
        pd_editor_field_set(ed, ed->drag_id, v);
    }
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
        if (ed->pressed_pad >= 0)
        {
            ed_audition(ed, ed->pressed_pad, 0);
            ed->pressed_pad = -1;
        }
        ed->drag_kind = DRAG_NONE;
        return;
    }
    if (button != 1) return;
    ed->mouse_down = 1;
    ed->tick_count++;

    /* file browser overlay consumes everything */
    if (ed->fb_mode != FB_NONE)
    {
        float list_x = ED_FB_X + 16, list_y = ED_FB_Y + 120;
        float list_w = ED_FB_W - 32, row_h = 22.0f;
        int visible = (ED_FB_H - 58 - 120) / 22;
        int i;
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
                        ed_fb_join(path, (int)sizeof path, ed->fb_dir, "..");
                        /* normalise by hand: strip last component */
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
        if (ed_in_rect(lx, ly, list_x, ED_FB_Y + 48, list_w, 26)) { ed->focus = TF_FBDIR; return; }
        if (ed_in_rect(lx, ly, list_x, ED_FB_Y + 82, list_w, 26)) { ed->focus = TF_FBFNAME; return; }
        if (ed_in_rect(lx, ly, ED_FB_X + ED_FB_W - 220, ED_FB_Y + ED_FB_H - 48, 100, 34))
        {
            ed_fb_confirm(ed);
            return;
        }
        if (ed_in_rect(lx, ly, ED_FB_X + ED_FB_W - 110, ED_FB_Y + ED_FB_H - 48, 94, 34))
        {
            ed_fb_close(ed);
            return;
        }
        return;
    }

    /* text fields */
    if (ed_in_rect(lx, ly, ED_HDR_NAME_X, ED_HDR_NAME_Y, ED_HDR_NAME_W, ED_HDR_NAME_H))
    { ed_commit_text(ed); ed->focus = TF_PATCHNAME; return; }
    if (ed_in_rect(lx, ly, 10, ED_PADNAME_Y, 170, 24))
    { ed_commit_text(ed); ed->focus = TF_PADNAME; return; }
    if (ed->focus != TF_NONE) ed_blur(ed);

    /* pads */
    {
        int pad = ed_hit_pad(ed, lx, ly);
        if (pad >= 0)
        {
            if (pad != ed->sel_pad) pd_editor_load_pad(ed, pad);
            ed->pressed_pad = pad;
            ed_audition(ed, pad, 1);
            return;
        }
    }

    /* header: category stepper */
    if (ed_in_rect(lx, ly, ED_CAT_X, ED_HDR_NAME_Y, 30, ED_HDR_NAME_H))
    {
        int cat = (ed->patch.category + 2) % 3;
        pd_instance_set_patch_category(ed->inst, cat);
        pd_editor_sync_params(ed);
        return;
    }
    if (ed_in_rect(lx, ly, ED_CAT_X + ED_CAT_W - 30, ED_HDR_NAME_Y, 30, ED_HDR_NAME_H))
    {
        int cat = (ed->patch.category + 1) % 3;
        pd_instance_set_patch_category(ed->inst, cat);
        pd_editor_sync_params(ed);
        return;
    }

    /* program stepper */
    if (ed_in_rect(lx, ly, ED_PROG_X, ED_PROG_Y, 34, 28)) { ed_step_program(ed, -1); return; }
    if (ed_in_rect(lx, ly, ED_PROG_X + ED_PROG_W - 34, ED_PROG_Y, 34, 28)) { ed_step_program(ed, 1); return; }

    /* import/export buttons */
    if (ed_in_rect(lx, ly, ED_BTN_IMPORT_X, ED_BTN_Y, ED_BTN_IMPORT_W, ED_BTN_H)) { ed_fb_open(ed, FB_IMPORT); return; }
    if (ed_in_rect(lx, ly, ED_BTN_EXPORT_X, ED_BTN_Y, ED_BTN_EXPORT_W, ED_BTN_H)) { ed_fb_open(ed, FB_EXPORT_JSON); return; }
    if (ed_in_rect(lx, ly, ED_BTN_FW_X, ED_BTN_Y, ED_BTN_FW_W, ED_BTN_H)) { ed_fb_open(ed, FB_EXPORT_BIN); return; }

    /* factory reset */
    if (ed_in_rect(lx, ly, 188, ED_PADNAME_Y, 86, 24))
    {
        ed_set_kind(ed, 0);
        pd_editor_set_status(ed, "Pad reset to factory");
        return;
    }

    /* kind stepper */
    if (ed_in_rect(lx, ly, 10, ED_KIND_Y, 30, 26)) { ed_set_kind(ed, ed->cur.kind - 1); return; }
    if (ed_in_rect(lx, ly, 10 + 274 - 30, ED_KIND_Y, 30, 26)) { ed_set_kind(ed, ed->cur.kind + 1); return; }

    /* designer sliders (freq, p1, p2, pan, level, ens) + steppers */
    {
        static const int fields[6] = { DF_FREQ, DF_P1, DF_P2, DF_PAN, DF_LEVEL, DF_ENS };
        int i;
        const KindSpec *ks = pd_editor_kind_spec(ed->cur.kind);
        for (i = 0; i < 6; i++)
        {
            float ry = ED_DSLIDER_Y0 + i * ED_SLIDER_ROW;
            int field = fields[i];
            int mode = (field == DF_P1) ? ks->p1mode : (field == DF_P2) ? ks->p2mode : 1;
            if (!ed_in_rect(lx, ly, 10, ry, 274, ED_SLIDER_ROW)) continue;
            if (mode == 2)
            {
                float v = pd_editor_field_get(ed, field);
                /* stepper box drawn at x=80..232 (40px arrow zones) */
                if (lx >= 80 && lx < 120) pd_editor_field_set(ed, field, v - 1.0f);
                else if (lx > 232 - 40 && lx <= 232) pd_editor_field_set(ed, field, v + 1.0f);
                return;
            }
            if (mode == 0) return;
            if (field == DF_FREQ && !ks->freq_shown) return;
            {
                int dbl = (ed->last_click_id == 1000 + field && ed->tick_count - ed->last_click_tick < 25);
                ed->last_click_id = 1000 + field;
                ed->last_click_tick = ed->tick_count;
                if (dbl)
                {
                    pd_editor_field_set(ed, field, ed_field_default(field));
                    return;
                }
            }
            ed->drag_kind = DRAG_SLIDER_FIELD;
            ed->drag_id = field;
            ed->drag_track_x0 = 10 + 70;
            ed->drag_track_x1 = 10 + 274 - 56;
            ed->drag_start_value = pd_editor_field_get(ed, field);
            ed_slider_drag_to(ed, lx);
            return;
        }
    }

    /* voice sliders (12 ctrl params) */
    {
        static const int vpar[12] =
        {
            PD_PAR_BRIGHTNESS, PD_PAR_DECAY, PD_PAR_HARDNESS, PD_PAR_METALLIC,
            PD_PAR_BODY, PD_PAR_BODY_Q, PD_PAR_HUMANIZE, PD_PAR_TUNE,
            PD_PAR_REVERB, PD_PAR_SPACE, PD_PAR_WIDTH, PD_PAR_TRANSPOSE
        };
        int i;
        for (i = 0; i < 12; i++)
        {
            float ry = ED_VOICE_Y0 + i * ED_VOICE_ROW;
            int id = vpar[i];
            if (!ed_in_rect(lx, ly, 292, ry, 272, ED_VOICE_ROW)) continue;
            {
                int dbl = (ed->last_click_id == 2000 + id && ed->tick_count - ed->last_click_tick < 25);
                ed->last_click_id = 2000 + id;
                ed->last_click_tick = ed->tick_count;
                if (dbl)
                {
                    const PdParamDef *d = pd_editor_param(ed, id);
                    if (d) ed_host_set(ed, id, d->def);
                    pd_editor_sync_params(ed);
                    return;
                }
            }
            ed->drag_kind = DRAG_SLIDER_PARAM;
            ed->drag_id = id;
            ed->drag_track_x0 = 292 + 70;
            ed->drag_track_x1 = 292 + 272 - 56;
            ed_slider_drag_to(ed, lx);
            return;
        }
    }

    /* master slider */
    if (ed_in_rect(lx, ly, 292, ED_MASTER_Y, 272, ED_VOICE_ROW))
    {
        ed->drag_kind = DRAG_SLIDER_PARAM;
        ed->drag_id = PD_PAR_MASTER;
        ed->drag_track_x0 = 292 + 70;
        ed->drag_track_x1 = 292 + 272 - 56;
        ed_slider_drag_to(ed, lx);
        return;
    }

    /* octave stepper */
    if (ed_in_rect(lx, ly, 292 + 70, ED_OCTAVE_Y, 34, 24))
    {
        float v = ed->params[PD_PAR_OCTAVE] - 1.0f;
        ed_host_set(ed, PD_PAR_OCTAVE, pd_param_clamp(PD_PAR_OCTAVE, v));
        pd_editor_sync_params(ed);
        return;
    }
    if (ed_in_rect(lx, ly, 292 + 272 - 90, ED_OCTAVE_Y, 34, 24))
    {
        float v = ed->params[PD_PAR_OCTAVE] + 1.0f;
        ed_host_set(ed, PD_PAR_OCTAVE, pd_param_clamp(PD_PAR_OCTAVE, v));
        pd_editor_sync_params(ed);
        return;
    }

    /* geometry / cymbal steppers: two steppers side by side (w=132 each);
       left arrow zone (26px) cycles down, right arrow zone up. */
    if (ly >= ED_GEO_STEP_Y && ly < ED_GEO_STEP_Y + 20)
    {
        int which = -1, dir = 0;
        if (lx >= 292 && lx < 292 + 26) { which = 0; dir = -1; }
        else if (lx >= 292 + 132 - 26 && lx < 292 + 132) { which = 0; dir = 1; }
        else if (lx >= 432 && lx < 432 + 26) { which = 1; dir = -1; }
        else if (lx >= 432 + 132 - 26 && lx < 432 + 132) { which = 1; dir = 1; }
        if (which >= 0)
        {
            if (ed->cur.kind == 16)
            {
                if (which == 0)
                {
                    int m = (int)ed->cur.geo.material + dir;
                    m %= MATERIAL_COUNT; if (m < 0) m += MATERIAL_COUNT;
                    ed->cur.geo.material = (PDMaterial)m;
                }
                else
                {
                    int s = (int)ed->cur.geo.shape + dir;
                    s %= SHAPE_COUNT; if (s < 0) s += SHAPE_COUNT;
                    ed->cur.geo.shape = (PDShape)s;
                }
                pd_editor_push_cur(ed);
                return;
            }
            if (ed->cur.kind == 17)
            {
                if (which == 0)
                {
                    int v = ed->cur.cym.profile + dir;
                    v %= CYMBAL_PROFILE_COUNT; if (v < 0) v += CYMBAL_PROFILE_COUNT;
                    ed->cur.cym.profile = v;
                }
                else
                {
                    int v = ed->cur.cym.material + dir;
                    v %= CYM_MAT_COUNT; if (v < 0) v += CYM_MAT_COUNT;
                    ed->cur.cym.material = v;
                }
                pd_editor_push_cur(ed);
                return;
            }
        }
    }
    if (lx >= 292 && lx < 292 + 272 && ly >= ED_GEO_SLIDER_Y0 && ly < ED_GEO_SLIDER_Y0 + 8 * ED_GEO_ROW)
    {
        static const int gfields[8] = { DF_GW, DF_GH, DF_GD, DF_WALL, DF_TENSION, DF_DAMP, DF_STRIKE, DF_WIRES };
        static const int cfields[5] = { DF_CYMDIAM, DF_CYMTHICK, DF_CYMBELL, DF_CYMWASH, DF_CYMSTRIKE };
        int idx = (int)((ly - ED_GEO_SLIDER_Y0) / ED_GEO_ROW);
        int field = -1;
        if (ed->cur.kind == 16 && idx >= 0 && idx < 8) field = gfields[idx];
        if (ed->cur.kind == 17 && idx >= 0 && idx < 5) field = cfields[idx];
        if (field >= 0)
        {
            int dbl = (ed->last_click_id == 3000 + field && ed->tick_count - ed->last_click_tick < 25);
            ed->last_click_id = 3000 + field;
            ed->last_click_tick = ed->tick_count;
            if (dbl)
            {
                pd_editor_field_set(ed, field, ed_field_default(field));
                return;
            }
            ed->drag_kind = DRAG_SLIDER_FIELD;
            ed->drag_id = field;
            ed->drag_track_x0 = 292 + 70;
            ed->drag_track_x1 = 292 + 272 - 56;
            ed_slider_drag_to(ed, lx);
            return;
        }
    }

    /* GM list */
    if (ed_in_rect(lx, ly, ED_GM_LIST_X, ED_GM_LIST_Y, ED_GM_LIST_W, ED_GM_LIST_H))
    {
        int row = (int)((ly - ED_GM_LIST_Y) / ED_GM_ROW) + ed->gm_scroll;
        if (row >= 0 && row < 47)
        {
            PDDesignSlot gm;
            if (pd_engine_gm_instrument(35 + row, &gm))
            {
                ed->cur = gm;
                pd_editor_push_cur(ed);
                ed_audition(ed, ed->sel_pad, 1);
                ed->pressed_pad = ed->sel_pad;
                ed->gm_pressed_row = row;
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
    if (ed->drag_kind == DRAG_SLIDER_PARAM || ed->drag_kind == DRAG_SLIDER_FIELD)
    {
        lx = pd_editor_to_logical_x(ed, px);
        ed_slider_drag_to(ed, lx);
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
    if (ed_in_rect(lx, ly, ED_GM_LIST_X, ED_GM_LIST_Y, ED_GM_LIST_W, ED_GM_LIST_H))
    {
        ed->gm_scroll -= delta_lines;
        if (ed->gm_scroll < 0) ed->gm_scroll = 0;
        if (ed->gm_scroll > 47 - 8) ed->gm_scroll = 47 - 8;
    }
}

void pd_editor_key(PdEditor *ed, int code, int down)
{
    if (!ed) return;
    if (ed->focus != TF_NONE)
    {
        int max = 0;
        char *buf = ed_focus_buf(ed, &max);
        if (!down) return;
        if (code == 27)   /* escape: cancel */
        {
            if (ed->focus == TF_PATCHNAME) ed_copy(ed->patch_name_buf, (int)sizeof ed->patch_name_buf, ed->patch.name);
            if (ed->focus == TF_PADNAME) ed_copy(ed->pad_name_buf, (int)sizeof ed->pad_name_buf, ed->patch.padNames[ed->sel_pad]);
            if (ed->fb_mode != FB_NONE) ed_fb_close(ed);
            ed->focus = TF_NONE;
            return;
        }
        if (code == 13 || code == 10)
        {
            if (ed->fb_mode != FB_NONE && (ed->focus == TF_FBDIR || ed->focus == TF_FBFNAME))
            {
                if (ed->focus == TF_FBDIR) ed_fb_rebuild(ed);
                else ed_fb_confirm(ed);
            }
            else
            {
                ed_blur(ed);
            }
            return;
        }
        if (!buf) return;
        if (code == 8)
        {
            int n = (int)strlen(buf);
            if (n > 0) buf[n - 1] = 0;
            if (ed->focus == TF_FBDIR) ed_fb_rebuild(ed);
            return;
        }
        /* printable characters arrive via pd_editor_char() */
        (void)buf; (void)max;
        return;
    }
    if (ed->fb_mode != FB_NONE)
    {
        if (code == 27 && down) ed_fb_close(ed);
        return;
    }
    /* pad keyboard: 1234 / qwer / asdf / zxcv */
    if (code >= 'A' && code <= 'Z') code += 32;
    {
        static const char rows[] = "1234qwerasdfzxcv";
        const char *hit = NULL;
        int i;
        for (i = 0; i < 16; i++)
            if (rows[i] == code) hit = rows + i;
        if (hit)
        {
            int pad = (int)(hit - rows);
            if (down)
            {
                pd_editor_sync_params(ed);
                if (pad != ed->sel_pad) pd_editor_load_pad(ed, pad);
                ed_audition(ed, pad, 1);
            }
            else
            {
                ed_audition(ed, pad, 0);
            }
            return;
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
        int n = (int)strlen(buf);
        if (n + 1 < max) { buf[n] = (char)unicode; buf[n + 1] = 0; }
    }
    else if (unicode >= 128 && unicode < 0x800)
    {
        int n = (int)strlen(buf);
        if (n + 2 < max)
        {
            buf[n] = (char)(0xC0 | (unicode >> 6));
            buf[n + 1] = (char)(0x80 | (unicode & 63));
            buf[n + 2] = 0;
        }
    }
}

int pd_editor_tick(PdEditor *ed)
{
    int i, need = 0;
    if (!ed) return 0;
    ed->tick_count++;
    for (i = 0; i < 16; i++)
        if (ed->flash[i] > 0) { ed->flash[i]--; need = 1; }
    if (ed->focus != TF_NONE && (ed->tick_count % 16) == 0) need = 1;
    if (ed->status_ticks > 0) { ed->status_ticks--; need = 1; }
    return need;
}
