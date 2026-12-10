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

static void host_set_param(void *ud, int id, float v) { (void)ud; (void)id; (void)v; }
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
    host.push_note = host_push_note;
    host.all_notes_off = host_all_off;
    host.grab_keyboard = host_grab;
    ed = pd_editor_create(inst, &host);
    if (!ed) { fprintf(stderr, "editor create failed\n"); return 1; }

    if (strcmp(state, "effects") == 0) ed->tab = TAB_EFFECTS;
    else if (strcmp(state, "presets") == 0) ed->tab = TAB_PRESETS;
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
