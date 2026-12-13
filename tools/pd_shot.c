/* pd_shot - render the editor to a PNG for visual QA (dev tool).
 *
 * Usage: pd_shot <out.png> [pads|presets|gm|effects|drum|drumgeo|phys|physcym|physperc] [scale]
 * Draws one frame at 880x640*scale through the real pd_editor_draw
 * (Raylib offscreen when available, software rasterizer otherwise)
 * and exports it as PNG. Not shipped in packages.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pd_instance.h"
#include "pd_editor.h"
#include "pd_editor_internal.h"
#include "gui/pd_raylib.h"

static void host_set_param(void *ud, int id, float v)
{
    /* forward to the instance like the real plugin host does */
    pd_instance_set_param((PdInstance *)ud, id, v);
}
static void host_push_note(void *ud, int note, int vel) { (void)ud; (void)note; (void)vel; }
static void host_all_off(void *ud) { (void)ud; }
static void host_grab(void *ud, int grab) { (void)ud; (void)grab; }

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "shot.png";
    const char *state = argc > 2 ? argv[2] : "pads";
    int scale = argc > 3 ? atoi(argv[3]) : 1;
    PdInstance *inst;
    PdEditorHost host;
    PdEditor *ed;
    int fb_w, fb_h, x, y, ok;
    uint32_t *pixels;
    unsigned char *rgba;
    Image img;

    if (scale < 1) scale = 1;
    if (scale > 3) scale = 3;
    fb_w = ED_W * scale;
    fb_h = ED_H * scale;

    inst = pd_instance_create();
    if (!inst) { fprintf(stderr, "instance create failed\n"); return 1; }
    memset(&host, 0, sizeof host);
    host.set_param = host_set_param;
    host.ud = inst;
    host.push_note = host_push_note;
    host.all_notes_off = host_all_off;
    host.grab_keyboard = host_grab;
    ed = pd_editor_create(inst, &host);
    if (!ed) { fprintf(stderr, "editor create failed\n"); return 1; }

    if (strcmp(state, "effects") == 0) ed->tab = TAB_EFFECTS;
    else if (strcmp(state, "presets") == 0) ed->tab = TAB_PRESETS;
    else if (strcmp(state, "instlist") == 0)
    {
        ed->tab = TAB_PADS;
        ed->dd_open = DD_PADINST;
        ed->dd_scroll = 0;
    }
    else if (strcmp(state, "cymtest") == 0)
    {
        /* Crash pad (7): alloy B20 -> Nickel -> Brass -> B20 */
        float my = ED_PD_Y + 92 + 32 + 32 + 14;
        float dy2 = ED_PD_Y + 92 + 98;
        PDDesignSlot ds3;
        int rows[3] = { 3, 2, 0 };
        int ri;
        pd_editor_resize(ed, fb_w, fb_h);
        pd_editor_load_pad(ed, 7);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 0);
        pd_editor_draw(ed, pixels, fb_w, fb_h);
        printf("crash open: kind=%d fam=%d cymmat=%d (%s) reg=%d\n", ed->cur.kind, ed->phys_family,
               ed->cur.cym.material, pd_engine_cym_material_name(ed->cur.cym.material), ed->phys_registry);
        for (ri = 0; ri < 3; ri++)
        {
            pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 1);
            pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 0);
            printf("  open%d dd=%d (want 10=DD_CYM_MATERIAL)\n", ri + 1, ed->dd_open);
            pd_editor_mouse(ed, 500 * scale, (int)((dy2 + rows[ri] * 24 + 12) * scale), 1, 1);
            pd_editor_mouse(ed, 500 * scale, (int)((dy2 + rows[ri] * 24 + 12) * scale), 1, 0);
            printf("  pick%d row=%d cymmat=%d (%s) kind=%d eng=%d (%s)\n", ri + 1, rows[ri],
                   ed->cur.cym.material, pd_engine_cym_material_name(ed->cur.cym.material), ed->cur.kind,
                   pd_instance_design_get_slot(inst, (int)ed->params[0], 7, &ds3) ? ds3.cym.material : -1,
                   pd_instance_design_get_slot(inst, (int)ed->params[0], 7, &ds3) ? pd_engine_cym_material_name(ds3.cym.material) : "?");
            pd_editor_draw(ed, pixels, fb_w, fb_h);
        }
    }
    else if (strcmp(state, "matkick") == 0)
    {
        /* exact repro: Kick pad, Maple -> Birch -> Maple -> Oak */
        float my = ED_PD_Y + 92 + 32 + 32 + 14;
        float dy2 = ED_PD_Y + 92 + 98;
        PDDesignSlot ds3;
        pd_editor_resize(ed, fb_w, fb_h);
        pd_editor_load_pad(ed, 0);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 0);
        pd_editor_draw(ed, pixels, fb_w, fb_h);
        printf("kick open: kind=%d mat=%d (%s) reg=%d name=%s\n", ed->cur.kind, (int)ed->cur.geo.material,
               pd_engine_material_name((int)ed->cur.geo.material), ed->phys_registry,
               ed->phys_registry >= 0 ? pd_editor_inst_name(ed->phys_registry) : "(none)");
        /* 1: Maple -> Birch (row 1) */
        pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 1);
        pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 0);
        printf("  open1 dd=%d scroll=%d\n", ed->dd_open, ed->dd_scroll);
        pd_editor_mouse(ed, 500 * scale, (int)((dy2 + 1 * 24 + 12) * scale), 1, 1);
        pd_editor_mouse(ed, 500 * scale, (int)((dy2 + 1 * 24 + 12) * scale), 1, 0);
        printf("  pick1 mat=%d (%s) kind=%d eng=%d\n", (int)ed->cur.geo.material,
               pd_engine_material_name((int)ed->cur.geo.material), ed->cur.kind,
               pd_instance_design_get_slot(inst, (int)ed->params[0], 0, &ds3) ? (int)ds3.geo.material : -1);
        pd_editor_draw(ed, pixels, fb_w, fb_h);
        /* 2: Birch -> Maple (row 0) */
        pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 1);
        printf("  open2-down dd=%d\n", ed->dd_open);
        pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 0);
        printf("  open2 dd=%d scroll=%d\n", ed->dd_open, ed->dd_scroll);
        pd_editor_draw(ed, pixels, fb_w, fb_h);
        pd_editor_mouse(ed, 500 * scale, (int)((dy2 + 12) * scale), 1, 1);
        pd_editor_mouse(ed, 500 * scale, (int)((dy2 + 12) * scale), 1, 0);
        printf("  pick2 mat=%d (%s) kind=%d eng=%d\n", (int)ed->cur.geo.material,
               pd_engine_material_name((int)ed->cur.geo.material), ed->cur.kind,
               pd_instance_design_get_slot(inst, (int)ed->params[0], 0, &ds3) ? (int)ds3.geo.material : -1);
        pd_editor_draw(ed, pixels, fb_w, fb_h);
        /* 3: -> Oak (row 3) */
        pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 1);
        pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 0);
        printf("  open3 dd=%d scroll=%d\n", ed->dd_open, ed->dd_scroll);
        pd_editor_mouse(ed, 500 * scale, (int)((dy2 + 3 * 24 + 12) * scale), 1, 1);
        pd_editor_mouse(ed, 500 * scale, (int)((dy2 + 3 * 24 + 12) * scale), 1, 0);
        printf("  pick3 mat=%d (%s) kind=%d eng=%d\n", (int)ed->cur.geo.material,
               pd_engine_material_name((int)ed->cur.geo.material), ed->cur.kind,
               pd_instance_design_get_slot(inst, (int)ed->params[0], 0, &ds3) ? (int)ds3.geo.material : -1);
    }
    else if (strcmp(state, "matreal") == 0)
    {
        /* realistic flow at 2x: open designer, click Material field,
           click Steel row, then click Material again, click Maple row */
        pd_editor_resize(ed, fb_w, fb_h);
        pd_editor_load_pad(ed, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 0);
        pd_editor_draw(ed, pixels, fb_w, fb_h);
        {
            float my = ED_PD_Y + 92 + 32 + 32 + 14;
            float dy2 = ED_PD_Y + 92 + 98;
            /* 1st: open + Steel (row 4) */
            pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 1);
            pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 0);
            printf("r1 open dd=%d\n", ed->dd_open);
            pd_editor_mouse(ed, 500 * scale, (int)((dy2 + 4 * 24 + 12) * scale), 1, 1);
            pd_editor_mouse(ed, 500 * scale, (int)((dy2 + 4 * 24 + 12) * scale), 1, 0);
            printf("r1 pick mat=%d (%s) kind=%d\n", (int)ed->cur.geo.material,
                   pd_engine_material_name((int)ed->cur.geo.material), ed->cur.kind);
            pd_editor_draw(ed, pixels, fb_w, fb_h);
            /* 2nd: open + Maple (row 0) */
            pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 1);
            printf("r2 open-down dd=%d\n", ed->dd_open);
            pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 0);
            printf("r2 open dd=%d\n", ed->dd_open);
            pd_editor_draw(ed, pixels, fb_w, fb_h);
            pd_editor_mouse(ed, 500 * scale, (int)((dy2 + 12) * scale), 1, 1);
            pd_editor_mouse(ed, 500 * scale, (int)((dy2 + 12) * scale), 1, 0);
            printf("r2 pick mat=%d (%s) kind=%d\n", (int)ed->cur.geo.material,
                   pd_engine_material_name((int)ed->cur.geo.material), ed->cur.kind);
            pd_editor_draw(ed, pixels, fb_w, fb_h);
        }
    }
    else if (strcmp(state, "matshot") == 0)
    {
        pd_editor_resize(ed, fb_w, fb_h);
        pd_editor_load_pad(ed, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 0);
        /* open Material dropdown visual */
        {
            float my = ED_PD_Y + 92 + 32 + 32 + 14;
            pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 1);
            pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 0);
            printf("matshot: dd=%d\n", ed->dd_open);
        }
    }
    else if (strcmp(state, "mattest2") == 0)
    {
        /* two consecutive material changes on the same pad */
        int sidx = -1, i;
        PDDesignSlot ds3;
        pd_editor_resize(ed, fb_w, fb_h);
        pd_editor_load_pad(ed, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 0);
        for (i = 0; i < pd_engine_geometry_material_count(); i++)
            if (strcmp(pd_engine_material_name(i), "Steel") == 0) { sidx = i; break; }
        /* first change: open Material, click Steel */
        {
            float my = ED_PD_Y + 92 + 32 + 32 + 14;
            float dy2 = ED_PD_Y + 92 + 98;
            int row = sidx;
            pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 1);
            pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 0);
            printf("1st open: dd=%d scroll=%d\n", ed->dd_open, ed->dd_scroll);
            ed->dd_scroll = row > 7 ? row - 7 : 0; row -= ed->dd_scroll;
            pd_editor_mouse(ed, 500 * scale, (int)((dy2 + row * 24 + 12) * scale), 1, 1);
            pd_editor_mouse(ed, 500 * scale, (int)((dy2 + row * 24 + 12) * scale), 1, 0);
            printf("1st pick: kind=%d mat=%d (%s) dd=%d scroll=%d\n", ed->cur.kind, (int)ed->cur.geo.material,
                   pd_engine_material_name((int)ed->cur.geo.material), ed->dd_open, ed->dd_scroll);
        }
        /* second change: open Material again, click Maple (index 0).
           NOTE: after promotion the dialog re-renders with phys scroll
           etc.; same field rect must still hit. */
        {
            float my = ED_PD_Y + 92 + 32 + 32 + 14;
            float dy2 = ED_PD_Y + 92 + 98;
            pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 1);
            printf("2nd open down: dd=%d (want 5=DD_MATERIAL)\n", ed->dd_open);
            pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 0);
            printf("2nd open: dd=%d scroll=%d\n", ed->dd_open, ed->dd_scroll);
            /* Maple is row 0 of the list; click first visible row */
            pd_editor_mouse(ed, 500 * scale, (int)((dy2 + 12) * scale), 1, 1);
            pd_editor_mouse(ed, 500 * scale, (int)((dy2 + 12) * scale), 1, 0);
            printf("2nd pick: kind=%d mat=%d (%s) dd=%d\n", ed->cur.kind, (int)ed->cur.geo.material,
                   pd_engine_material_name((int)ed->cur.geo.material), ed->dd_open);
            if (pd_instance_design_get_slot(inst, (int)ed->params[0], 1, &ds3))
                printf("engine: kind=%d mat=%d (%s)\n", (int)ds3.kind, (int)ds3.geo.material,
                       pd_engine_material_name((int)ds3.geo.material));
        }
    }
    else if (strcmp(state, "mattest") == 0)
    {
        /* open Physical on factory Snare (kind 2), pick Steel via dropdown */
        PDDesignSlot ds3;
        pd_editor_resize(ed, fb_w, fb_h);
        pd_editor_load_pad(ed, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 0);
        printf("open: dlg=%d kind=%d mat=%d registry=%d\n", ed->dialog, ed->cur.kind, (int)ed->cur.geo.material, ed->phys_registry);
        /* Material dropdown row: fy after title(32)+Shape(32) at dy+92 */
        {
            float my = ED_PD_Y + 92 + 32 + 32 + 14;
            pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 1);
            pd_editor_mouse(ed, 500 * scale, (int)(my * scale), 1, 0);
            printf("after material open: dd=%d (want %d)\n", ed->dd_open, 9 /* DD_MATERIAL? check enum */);
        }
        /* click Steel row (index of MATERIAL_STEEL) */
        {
            int sidx = -1, i;
            for (i = 0; i < pd_engine_geometry_material_count(); i++)
                if (strcmp(pd_engine_material_name(i), "Steel") == 0) { sidx = i; break; }
            printf("steel idx=%d name=%s\n", sidx, sidx >= 0 ? pd_engine_material_name(sidx) : "(none)");
            if (sidx >= 0)
            {
                /* popup top = PD_Y+92 + 98 (second dropdown row, 32px rows) */
                float dy2 = ED_PD_Y + 92 + 98;
                int row = sidx;
                ed->dd_scroll = row > 7 ? row - 7 : 0;
                row -= ed->dd_scroll;
                pd_editor_mouse(ed, 500 * scale, (int)((dy2 + row * 24 + 12) * scale), 1, 1);
                pd_editor_mouse(ed, 500 * scale, (int)((dy2 + row * 24 + 12) * scale), 1, 0);
                printf("after pick: kind=%d mat=%d (%s)\n", ed->cur.kind, (int)ed->cur.geo.material,
                       pd_engine_material_name((int)ed->cur.geo.material));
                if (pd_instance_design_get_slot(inst, (int)ed->params[0], 1, &ds3))
                    printf("engine slot: kind=%d mat=%d (%s) width=%.1f\n", (int)ds3.kind, (int)ds3.geo.material,
                           pd_engine_material_name((int)ds3.geo.material), (double)ds3.geo.width);
            }
        }
    }
    else if (strcmp(state, "knobtest") == 0)
    {
        /* open Physical Designer on pad 1 (Snare), drag Tension knob up */
        pd_editor_resize(ed, fb_w, fb_h);
        pd_editor_load_pad(ed, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 0);
        printf("open: dlg=%d fam=%d kind=%d tension=%.3f registry=%d name=%s\n", ed->dialog, ed->phys_family, ed->cur.kind, (double)ed->cur.geo.tension, ed->phys_registry, ed->phys_registry >= 0 ? pd_editor_inst_name(ed->phys_registry) : "(none)");
        /* Tension is geometry index 4 (row 1, col 0): gx=dx+272, cell 102 */
        {
            float gx = ED_PD_X + 272.0f;
            float grid_top = ED_PD_Y + 92 + 32 + 32 + 32 + 12;   /* title+2 dropdowns+gap */
            float cx = gx + 51.0f;
            float top = grid_top + 1.0f * (2.0f * ED_PHYS_KNOB_R + 36.0f);
            float cy = top + ED_PHYS_KNOB_R;
            printf("tension knob logical cx=%.0f cy=%.0f (grid_top=%.0f)\n", (double)cx, (double)cy, (double)grid_top);
            pd_editor_mouse(ed, (int)(cx * scale), (int)(cy * scale), 1, 1);
            printf("after grab: drag=%d id=%d knob=%d start_t=%.3f start_ly=%.1f\n",
                   ed->drag_kind, ed->drag_id, ed->drag_knob, (double)ed->drag_start_t, (double)ed->drag_start_ly);
            pd_editor_motion(ed, (int)(cx * scale), (int)((cy - 80.0f) * scale));
            printf("after drag up: tension=%.3f width=%.1f\n", (double)ed->cur.geo.tension, (double)ed->cur.geo.width);
            pd_editor_mouse(ed, (int)(cx * scale), (int)((cy - 80.0f) * scale), 1, 0);
            printf("after release: drag=%d knob=%d tension=%.3f\n", ed->drag_kind, ed->drag_knob, (double)ed->cur.geo.tension);
            {
                PDDesignSlot ds2;
                int ok = pd_instance_design_get_slot(inst, (int)ed->params[0], 1, &ds2);
                printf("engine slot: ok=%d kind=%d tension=%.3f width=%.1f\n", ok, (int)ds2.kind, (double)ds2.geo.tension, (double)ds2.geo.width);
            }
            /* audition renders audio? (smoke) */
            {
                float ol[256], orr[256];
                PdMidiEvent ev2[1];
                int i, nz = 0;
                ev2[0].frame = 0; ev2[0].status = 0x90; ev2[0].data1 = 85; ev2[0].data2 = 110;
                pd_instance_process(inst, ol, orr, 256, ev2, 1);
                for (i = 0; i < 256; i++) if (ol[i] != 0.0f || orr[i] != 0.0f) nz++;
                printf("audition nonzero samples: %d/256\n", nz);
            }
        }
    }
    else if (strcmp(state, "setpadtest") == 0)
    {
        /* simulate: import a patch (apply), then pick an instrument + SET PAD */
        PDPatch up;
        int i, di = -1;
        pd_patch_init_factory(&up, 0);
        pd_patch_sanitize_name(up.name, PD_PATCH_NAME_MAX, "Imp", "Imp");
        up.slots[1].kind = 2; up.slots[1].freq = 190.0f; up.slots[1].p2 = 0.3f;
        pd_patch_seal(&up);
        pd_instance_apply_patch(inst, &up);
        pd_editor_refresh(ed);
        pd_editor_load_pad(ed, 1);
        printf("after import apply: sel=%d kind=%d inst=%d\n", ed->sel_pad, ed->cur.kind, pd_editor_pad_inst(ed, 1));
        for (i = 0; i < pd_editor_inst_count(); i++)
            if (strcmp(pd_editor_inst_name(i), "Kick") == 0) { di = i; break; }
        printf("Kick registry idx=%d\n", di);
        if (di >= 0)
        {
            /* open dropdown + click the Kick row. The list has a heading
               row first; scroll so Kick (di-th entry) is visible. */
            ed->dd_open = DD_PADINST;
            pd_editor_resize(ed, fb_w, fb_h);
            {
                int row = di;   /* list row (0 = heading, entries follow) */
                int cy2;
                ed->dd_scroll = row > 7 ? row - 7 : 0;
                row -= ed->dd_scroll;
                cy2 = ED_PADBAR_Y + ED_PADBAR_H + 2 + row * 24 + 12;
                printf("clicking Kick row %d at y=%d scroll=%d\n", row, cy2, ed->dd_scroll);
                pd_editor_mouse(ed, 300 * scale, cy2 * scale, 1, 1);
                printf("after down: kind=%d inst=%d dd=%d\n", ed->cur.kind, pd_editor_pad_inst(ed, 1), ed->dd_open);
                pd_editor_mouse(ed, 300 * scale, cy2 * scale, 1, 0);
            }
            printf("after pick: kind=%d inst=%d name=%s\n", ed->cur.kind,
                   pd_editor_pad_inst(ed, 1), pd_editor_pad_display_name(ed, 1));
        }
        /* now SET PAD button (532,182) */
        pd_editor_mouse(ed, 600 * scale, (ED_PADBAR_Y + 14) * scale, 1, 1);
        pd_editor_mouse(ed, 600 * scale, (ED_PADBAR_Y + 14) * scale, 1, 0);
        printf("after SET PAD: kind=%d inst=%d name=%s\n", ed->cur.kind,
               pd_editor_pad_inst(ed, 1), pd_editor_pad_display_name(ed, 1));
    }
    else if (strcmp(state, "physlist") == 0)
    {
        int di = -1, i, pos = -1, seen = -1;
        pd_editor_load_pad(ed, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 0);
        for (i = 0; i < pd_editor_inst_count(); i++)
            if (strcmp(pd_editor_inst_name(i), "Deep Snare") == 0) { di = i; break; }
        pos = pd_editor_inst_position_in_category(di);
        seen = pos;
        (void)seen;
        printf("physlist: dialog=%d fam=%d registry=%d pos=%d scroll=%d di=%d diName=%s diCat=%s\n",
               ed->dialog, ed->phys_family, ed->phys_registry, pos, ed->phys_scroll, di,
               di >= 0 ? pd_editor_inst_name(di) : "(none)",
               di >= 0 ? pd_editor_inst_category(di) : "(none)");
        ed->phys_scroll = pos > 7 ? pos - 7 : 0;
        printf("physlist after scroll set: scroll=%d\n", ed->phys_scroll);
        if (pos >= 0)
        {
            int row = pos - ed->phys_scroll;
            int cy2 = 104 + row * 30 + 15;
            printf("clicking (150,%d) row=%d\n", cy2, row);
            pd_editor_mouse(ed, 150 * scale, cy2 * scale, 1, 1);
            pd_editor_mouse(ed, 150 * scale, cy2 * scale, 1, 0);
            printf("after pick: registry=%d name=%s kind=%d\n", ed->phys_registry,
                   ed->phys_registry >= 0 ? pd_editor_inst_name(ed->phys_registry) : "(none)",
                   ed->cur.kind);
        }
    }
    else if (strcmp(state, "latin") == 0)
    {
        /* PROG env picks the program (default 1 = Latin) */
        const char *pe = getenv("PROG");
        int p = pe ? atoi(pe) : 1;
        pd_editor_resize(ed, fb_w, fb_h);
        pd_editor_set_program(ed, p);
        ed->tab = TAB_PADS;
        printf("prog set: %d (params=%d)\n", p, (int)ed->params[0]);
    }
    else if (strcmp(state, "userpresets") == 0)
    {
        /* write a test .pd, import it through the real path, show Presets */
        PDPatch p;
        const char *tp = "user_test_preset.pd";
        FILE *f = fopen(tp, "wb");
        pd_patch_init_factory(&p, 4);
        pd_patch_sanitize_name(p.name, PD_PATCH_NAME_MAX, "My Perc", "My Perc");
        p.category = PD_CAT_PERCUSSION;
        pd_patch_seal(&p);
        if (f) { fclose(f); pd_patch_write_file(tp, &p, 1); }
        ed->fb_mode = FB_IMPORT;
        snprintf(ed->fb_dir, sizeof ed->fb_dir, ".");
        snprintf(ed->fb_name, sizeof ed->fb_name, "%s", tp);
        /* same confirm path as the file browser Import button */
        {
            PDPatch q;
            if (pd_patch_read_file(tp, &q) == 0)
            {
                /* register + apply exactly like ed_fb_confirm does */
                pd_instance_apply_patch(inst, &q);
                if (ed->user_count >= ed->user_cap)
                {
                    int nc = ed->user_cap ? ed->user_cap * 2 : 8;
                    PDPatch *np = (PDPatch *)realloc(ed->user_presets, sizeof(PDPatch) * (size_t)nc);
                    if (np) { ed->user_presets = np; ed->user_cap = nc; }
                }
                if (ed->user_count < ed->user_cap)
                {
                    ed->user_presets[ed->user_count++] = q;
                    ed->user_active = ed->user_count - 1;
                }
                pd_editor_refresh(ed);
                pd_editor_load_pad(ed, ed->sel_pad);
            }
        }
        ed->fb_mode = FB_NONE;
        ed->tab = TAB_PRESETS;
        printf("user: count=%d active=%d\n", ed->user_count, ed->user_active);
    }
    else if (strcmp(state, "gm") == 0) ed->tab = TAB_GM;
    else if (strcmp(state, "gmbot") == 0) { ed->tab = TAB_GM; ed->gm_scroll = 8; }
    else if (strcmp(state, "drum") == 0 || strcmp(state, "drumgeo") == 0)
    {
        ed->tab = TAB_PADS;
        if (strcmp(state, "drumgeo") == 0)
        {
            ed->cur.kind = 16;
            pd_editor_field_set(ed, DF_GW, 30.0f);
            pd_editor_field_set(ed, DF_GH, 40.0f);
            pd_editor_field_set(ed, DF_GD, 30.0f);
            pd_editor_field_set(ed, DF_WALL, 8.0f);
        }
        ed->dialog = DLG_DRUM;
    }
    else if (strcmp(state, "chiptest") == 0)
    {
        pd_editor_load_pad(ed, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 0);
        printf("after DESIGNER: dialog=%d fam=%d item=%d\n", ed->dialog, ed->phys_family, ed->phys_item);
        pd_editor_mouse(ed, 216 * scale, 83 * scale, 1, 1);
        pd_editor_mouse(ed, 216 * scale, 83 * scale, 1, 0);
        printf("after chip click: dialog=%d fam=%d item=%d\n", ed->dialog, ed->phys_family, ed->phys_item);
    }
    else if (strcmp(state, "kicktop") == 0 || strcmp(state, "kickbot") == 0)
    {
        pd_editor_load_pad(ed, 0);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 0);
        printf("kick flow: dialog=%d fam=%d item=%d kind=%d\n", ed->dialog, ed->phys_family, ed->phys_item, ed->cur.kind);
        if (strcmp(state, "kickbot") == 0) ed->phys_rscroll = 100000;
    }
    else if (strcmp(state, "rimbot") == 0)
    {
        /* real flow: select the Rim pad (index 11), click DESIGNER, scroll to bottom */
        pd_editor_load_pad(ed, 11);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 1);
        pd_editor_mouse(ed, 169 * scale, 196 * scale, 1, 0);
        printf("rim flow: dialog=%d fam=%d item=%d kind=%d\n", ed->dialog, ed->phys_family, ed->phys_item, ed->cur.kind);
        ed->phys_rscroll = 100000;
    }
    else if (strstr(state, "phys") != NULL)
    {
        ed->tab = TAB_PADS;
        if (strstr(state, "cym")) ed->phys_family = 1;
        else if (strstr(state, "perc")) ed->phys_family = 3;
        else if (strstr(state, "met")) ed->phys_family = 2;
        if (strstr(state, "bot")) ed->phys_rscroll = 100000;
        ed->dialog = DLG_PHYS;
    }

    pixels = (uint32_t *)calloc((size_t)fb_w * (size_t)fb_h, sizeof(uint32_t));
    rgba = (unsigned char *)malloc((size_t)fb_w * (size_t)fb_h * 4u);
    if (!pixels || !rgba) { fprintf(stderr, "alloc failed\n"); return 1; }

    pd_editor_draw(ed, pixels, fb_w, fb_h);
    printf("raylib_active=%d\n", pd_raylib_ready());

    for (y = 0; y < fb_h; y++)
        for (x = 0; x < fb_w; x++)
        {
            uint32_t c = pixels[(size_t)y * (size_t)fb_w + (size_t)x];
            unsigned char *d = rgba + ((size_t)y * (size_t)fb_w + (size_t)x) * 4u;
            d[0] = (unsigned char)((c >> 16) & 255);
            d[1] = (unsigned char)((c >> 8) & 255);
            d[2] = (unsigned char)(c & 255);
            d[3] = 255;
        }
    img.data = rgba;
    img.width = fb_w;
    img.height = fb_h;
    img.mipmaps = 1;
    img.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    ok = ExportImage(img, out);
    printf("wrote %s (%s, %dx%d)\n", out, ok ? "ok" : "FAILED", fb_w, fb_h);

    free(rgba);
    free(pixels);
    pd_editor_destroy(ed);
    pd_instance_destroy(inst);
    return ok ? 0 : 1;
}
