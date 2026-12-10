/* test_editor - editor text-input path regression tests.
 *
 * Drives the REAL input path a user exercises: mouse click into the
 * Name field -> keyboard-focus grab -> character input -> patch name
 * changes; Backspace deletes; clicking the already-focused field
 * re-grabs (hosts steal OS focus back); Copy preset dialog autofocuses
 * its name field and the typed name lands in the copied preset.
 * Also covers the VST3 key mapping (pd_editor_map_vst3_key) for every
 * encoding hosts use. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pd_instance.h"
#include "pd_editor.h"
#include "pd_editor_internal.h"
#include "pd_patch.h"
#include "pd_phys_presets.h"

static int failures;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s (line %d)\n", msg, __LINE__); failures++; } } while (0)

static int grab_count;
static int grab_last;

static int last_param_id;
static float last_param_value;
static int param_set_count;
static void host_set_param(void *ud, int id, float v) { (void)ud; last_param_id = id; last_param_value = v; param_set_count++; }
static void host_push_note(void *ud, int note, int vel) { (void)ud; (void)note; (void)vel; }
static void host_all_off(void *ud) { (void)ud; }
static void host_grab(void *ud, int grab) { (void)ud; grab_count++; grab_last = grab; }

static void mouse_click(PdEditor *ed, int x, int y)
{
    pd_editor_mouse(ed, x, y, 1, 1);
    pd_editor_mouse(ed, x, y, 1, 0);
}

static int name_ends_with(PdInstance *inst, const char *suffix)
{
    PDPatch cap;
    size_t nl, sl;
    if (pd_instance_capture_patch(inst, &cap) != 0) return 0;
    nl = strlen(cap.name);
    sl = strlen(suffix);
    return nl >= sl && strcmp(cap.name + nl - sl, suffix) == 0;
}

static void check_map(int kc, int code, int want_code, int want_char, const char *msg)
{
    int is_char = -1;
    int got = pd_editor_map_vst3_key(kc, code, &is_char);
    if (got != want_code || is_char != want_char)
    {
        printf("FAIL: map(%d,%d) = %d/%d, want %d/%d (%s)\n", kc, code, got, is_char, want_code, want_char, msg);
        failures++;
    }
}

int main(void)
{
    PdInstance *inst = pd_instance_create();
    PdEditorHost host;
    PdEditor *ed;
    PDPatch cap0;
    int grabs_before;

    /* ---- VST3 key mapping: every host encoding ---- */
    check_map('a', 0, 'a', 1, "unicode char");
    check_map('A', 160, 'A', 1, "unicode wins over ascii-virt");   /* 128+('A'-'0')=145ish variant below */
    check_map(0, 128 + ('A' - '0'), 'A', 0, "Steinberg ascii-virt letter (unshifted, not a char)");
    check_map(0, 128 + ('7' - '0'), '7', 0, "Steinberg ascii-virt digit (unshifted, not a char)");
    check_map(0, 1, 8, 0, "KEY_BACK");
    check_map(8, 0, 8, 0, "unicode backspace");
    check_map(127, 0, 8, 0, "DEL char = backspace");
    check_map(0, 2, 9, 0, "KEY_TAB");
    check_map(0, 4, 13, 0, "KEY_RETURN");
    check_map(0, 19, 13, 0, "KEY_ENTER");
    check_map(13, 0, 13, 0, "unicode return");
    check_map(0, 6, 27, 0, "KEY_ESCAPE");
    check_map(0, 7, 32, 1, "KEY_SPACE is a char");
    check_map(' ', 0, 32, 1, "unicode space");
    check_map(0, 10, PD_KEY_HOME, 0, "KEY_HOME");
    check_map(0, 9, PD_KEY_END, 0, "KEY_END");
    check_map(0, 11, PD_KEY_LEFT, 0, "KEY_LEFT");
    check_map(0, 15, PD_KEY_PAGEUP, 0, "KEY_PAGEUP");
    check_map(0, 22, PD_KEY_DELETE, 0, "KEY_DELETE");
    check_map(0, 65, 'A', 0, "Windows VK letter fallback (unshifted, not a char)");
    check_map(0, 53, '5', 0, "Windows VK digit fallback (unshifted, not a char)");
    check_map(0, 46, PD_KEY_DELETE, 0, "Windows VK_DELETE fallback");
    check_map(0, 0, -1, 0, "empty event ignored");
    check_map(0, 20, -1, 0, "KEY_SNAPSHOT (unmapped) ignored");

    CHECK(inst != NULL, "instance created");
    memset(&host, 0, sizeof host);
    host.set_param = host_set_param;
    host.push_note = host_push_note;
    host.all_notes_off = host_all_off;
    host.grab_keyboard = host_grab;
    ed = pd_editor_create(inst, &host);
    CHECK(ed != NULL, "editor created");

    pd_instance_capture_patch(inst, &cap0);
    printf("initial patch name: '%s'\n", cap0.name);

    /* ---- click into Name field (96,38,330,26 -> centre 200,51) ---- */
    grabs_before = grab_count;
    mouse_click(ed, 200, 51);
    CHECK(pd_editor_has_text_focus(ed), "clicking Name field focuses it");
    CHECK(grab_count > grabs_before && grab_last == 1, "click grabs OS keyboard focus");

    /* ---- raw letter key events while focused must NOT play pads ----
       Backends used to feed VK/keysym codes ('A'=65) into pd_editor_key,
       whose lowercase + pad matcher turned A->1, S->2, H->6, J->7...
       Characters arrive via pd_editor_char instead. */
    {
        PDPatch capn, capn2;
        pd_instance_capture_patch(inst, &capn);
        pd_editor_key(ed, 'A', 1);
        pd_editor_key(ed, 'S', 1);
        pd_editor_key(ed, 'H', 1);
        pd_editor_key(ed, 'J', 1);
        CHECK(pd_editor_has_text_focus(ed), "letter keys keep text focus");
        pd_instance_capture_patch(inst, &capn2);
        CHECK(strcmp(capn.name, capn2.name) == 0,
              "letter key events do not insert digits while editing");
    }

    pd_editor_char(ed, 'X');
    pd_editor_char(ed, 'Y');
    pd_editor_char(ed, 'Z');
    CHECK(name_ends_with(inst, "XYZ"), "typed chars land in patch name (live commit)");

    /* ---- re-click while already focused must re-grab ---- */
    grabs_before = grab_count;
    mouse_click(ed, 210, 51);
    CHECK(pd_editor_has_text_focus(ed), "still focused after re-click");
    CHECK(grab_count > grabs_before, "re-click re-grabs keyboard focus (host steal-back)");

    /* ---- backspace deletes + commits ---- */
    pd_editor_key(ed, 8, 1);
    CHECK(name_ends_with(inst, "XY"), "backspace deletes and commits");

    /* ---- Escape blurs + releases ---- */
    grabs_before = grab_count;
    pd_editor_key(ed, 27, 1);
    CHECK(!pd_editor_has_text_focus(ed), "Escape blurs text field");
    CHECK(grab_count > grabs_before && grab_last == 0, "blur releases keyboard grab");

    /* typing with no focus must not change the name */
    pd_editor_char(ed, 'Q');
    CHECK(name_ends_with(inst, "XY"), "chars ignored when unfocused");

    /* ---- Effects knob: relative vertical drag + double-click reset ----
       Brightness knob (card VOICE, slot 0): center logical (81,258),
       default 0.5. Dragging up 80px of the 160px full range -> 1.0. */
    ed->tab = TAB_EFFECTS;
    param_set_count = 0;
    pd_editor_mouse(ed, 81, 258, 1, 1);
    CHECK(param_set_count == 0, "knob grab does not change the value");
    pd_editor_motion(ed, 81, 178);
    CHECK(param_set_count > 0 && last_param_id == PD_PAR_BRIGHTNESS &&
          last_param_value > 0.99f, "knob drag up drives Brightness to max");
    pd_editor_mouse(ed, 81, 178, 1, 0);
    mouse_click(ed, 81, 258);
    mouse_click(ed, 81, 258);
    CHECK(last_param_id == PD_PAR_BRIGHTNESS && last_param_value > 0.49f &&
          last_param_value < 0.51f, "knob double-click resets to default");
    ed->tab = TAB_PADS;

    /* ---- Copy preset dialog: autofocus + typed name wins ---- */
    mouse_click(ed, 498, 115);   /* Copy preset button */
    CHECK(pd_editor_has_text_focus(ed), "copy dialog autofocuses its name field");
    pd_editor_char(ed, '!');
    mouse_click(ed, 410, 348);   /* dialog Copy/confirm button */
    CHECK(name_ends_with(inst, "Copy!"), "copied preset takes the dialog name");

    /* ---- Physical Designer: guessed subcategory + draft semantics ----
       Regression: an undesigned factory snare pad (pad 2, "Snare")
       opened the designer with item 0 ("Kick Drum") highlighted and
       the kick preset committed to the pad. Firmware pdGuessItem
       matches by factory pad name ("Snare" -> "Snare Drum"), and
       opening the designer only drafts (no commit). */
    {
        PDPatch before, after;
        const char *fn = pd_engine_factory_pad_name(0, 1);
        CHECK(fn && strstr(fn, "Snare") != NULL, "Rock Kit pad 2 is the snare");
        CHECK(strcmp(PD_DRUM_ITEMS[1].name, "Snare Drum") == 0, "drum item 1 is Snare Drum");

        pd_editor_load_pad(ed, 1);
        pd_instance_capture_patch(inst, &before);

        mouse_click(ed, 169, 196);   /* DESIGNER toolbar button */
        CHECK(ed->dialog == DLG_PHYS, "DESIGNER opens Physical Designer");
        CHECK(ed->phys_family == 0, "snare pad guesses Drums family");
        CHECK(ed->phys_item == 1, "snare pad guesses Snare Drum item (not Kick)");

        pd_instance_capture_patch(inst, &after);
        CHECK(memcmp(&before.slots[1], &after.slots[1], sizeof(PDStoredInstr)) == 0 &&
              memcmp(&before.geo[1], &after.geo[1], sizeof(PDGeometry)) == 0,
              "opening designer does not commit a preset to the pad");

        mouse_click(ed, 216, 83);   /* Cymbals chip */
        CHECK(ed->phys_family == 1, "chip switches to Cymbals");
        pd_instance_capture_patch(inst, &after);
        CHECK(memcmp(&before.slots[1], &after.slots[1], sizeof(PDStoredInstr)) == 0,
              "switching category does not commit either");

        mouse_click(ed, 140, 83);   /* Drums chip back */
        CHECK(ed->phys_family == 0 && ed->phys_item == 1,
              "switching back to Drums re-guesses Snare Drum");

        mouse_click(ed, 150, 177);   /* preset list row 2: Deep Snare */
        CHECK(ed->phys_item == 2, "list pick selects Deep Snare");
        pd_instance_capture_patch(inst, &after);
        CHECK(after.slots[1].kind == 16 && after.geo[1].height == 20.0f,
              "picking a preset commits it to the pad");

        mouse_click(ed, 764, 34);    /* dialog X */
        CHECK(ed->dialog == DLG_NONE, "designer closes");
    }

    /* ---- designer value edits must not rename the pad ----
       Regression: tweaking a value broke the exact preset match and
       the pad flipped to a generic kind name ("Geometry drum"), and
       the title buffer seeded with the derived name could freeze it
       as a custom title. Tweaks keep the name; no custom title is
       written unless the user types in the title field. */
    {
        PDPatch cap2;
        PDDesignSlot fs;
        int pad = -1, i;
        char before[64];
        for (i = 0; i < 16; i++)
        {
            memset(&fs, 0, sizeof fs);
            if (pd_engine_factory_pad(0, i, &fs) && fs.kind && fs.kind != 16 && fs.kind != 17) { pad = i; break; }
        }
        CHECK(pad >= 0, "found a simple-kind factory pad");
        pd_editor_load_pad(ed, pad);
        snprintf(before, sizeof before, "%s", pd_editor_pad_display_name(ed, pad));
        pd_editor_field_set(ed, DF_FREQ, ed->cur.freq + 37.0f);
        CHECK(strcmp(pd_editor_pad_display_name(ed, pad), before) == 0,
              "freq tweak keeps factory pad name");
        pd_instance_capture_patch(inst, &cap2);
        CHECK(cap2.padNames[pad][0] == 0, "freq tweak writes no custom title");

        /* physical: pad 1 still carries Deep Snare from the section
           above; geo tweaks must keep that preset name */
        pd_editor_load_pad(ed, 1);
        mouse_click(ed, 169, 196);   /* DESIGNER */
        CHECK(ed->dialog == DLG_PHYS, "designer reopened");
        CHECK(ed->pad_title_buf[0] == 0, "title buffer holds custom only (placeholder is draw-only)");
        pd_editor_field_set(ed, DF_TENSION, 0.55f);
        CHECK(strcmp(pd_editor_pad_display_name(ed, 1), "Deep Snare") == 0,
              "tension tweak keeps preset name");
        pd_editor_field_set(ed, DF_DAMP, 0.60f);
        CHECK(strcmp(pd_editor_pad_display_name(ed, 1), "Deep Snare") == 0,
              "damping tweak keeps preset name");
        pd_instance_capture_patch(inst, &cap2);
        CHECK(cap2.padNames[1][0] == 0, "geo tweaks write no custom title");

        /* typing in the title field still sets the custom title */
        mouse_click(ed, 625, 118);   /* pad title field in Physical Designer */
        CHECK(pd_editor_has_text_focus(ed), "title field takes focus");
        pd_editor_char(ed, 'Q');
        pd_instance_capture_patch(inst, &cap2);
        CHECK(strcmp(cap2.padNames[1], "Q") == 0, "typed title becomes custom pad name");
        pd_editor_sync_params(ed);   /* (the draw loop does this every frame) */
        CHECK(strcmp(pd_editor_pad_display_name(ed, 1), "Q") == 0, "custom title wins display");

        mouse_click(ed, 764, 34);    /* dialog X */
        CHECK(ed->dialog == DLG_NONE, "designer closes after title edit");
    }

    /* ---- imported user presets: blue library, switch, edit, remove ----
       Import a Percussion-category patch named "My Perc" through the
       library helpers, verify blue-button switching restores its pads,
       name edits survive a factory round-trip, and removal works. */
    {
        PDPatch up;
        int uidx;
        pd_patch_init_factory(&up, 4);
        pd_patch_sanitize_name(up.name, PD_PATCH_NAME_MAX, "My Perc", "My Perc");
        up.category = PD_CAT_PERCUSSION;
        pd_patch_seal(&up);
        /* register + apply exactly like the import confirm does */
        if (ed->user_count >= ed->user_cap)
        {
            int nc = ed->user_cap ? ed->user_cap * 2 : 8;
            PDPatch *np = (PDPatch *)realloc(ed->user_presets, sizeof(PDPatch) * (size_t)nc);
            if (np) { ed->user_presets = np; ed->user_cap = nc; }
        }
        CHECK(ed->user_count < ed->user_cap, "user library has capacity");
        uidx = ed->user_count++;
        ed->user_presets[uidx] = up;
        ed->user_active = uidx;
        pd_instance_apply_patch(inst, &up);
        pd_editor_refresh(ed);
        pd_editor_load_pad(ed, ed->sel_pad);
        CHECK(pd_editor_user_active(ed) == uidx, "import marks preset active");
        CHECK(strcmp(ed->patch.name, "My Perc") == 0, "imported name shows in header");

        /* edit the name (header field live-commit path) */
        pd_instance_set_patch_name(inst, "My Perc 2");
        {
            PDPatch cap;
            pd_instance_capture_patch(inst, &cap);
            CHECK(strcmp(cap.name, "My Perc 2") == 0, "rename lands in patch");
        }
        /* switch to a factory preset: edits must be captured back */
        pd_editor_set_program(ed, 0);
        CHECK(pd_editor_user_active(ed) == -1, "factory switch clears active user preset");
        /* switch back: blue preset restores name + pads */
        pd_editor_user_apply(ed, uidx);
        CHECK(pd_editor_user_active(ed) == uidx, "blue preset re-activates");
        CHECK(strcmp(ed->patch.name, "My Perc 2") == 0, "edited name survives round-trip");

        /* remove via the Delete key on the Presets tab */
        ed->tab = TAB_PRESETS;
        pd_editor_key(ed, PD_KEY_DELETE, 1);
        CHECK(pd_editor_user_active(ed) == -1, "Delete removes active preset");
        CHECK(ed->user_count == 0, "library empty after removal");
        ed->tab = TAB_PADS;

        /* pad-level switch: blue designs must not leak into factory */
        {
            PDPatch bp;
            PDDesignSlot ds;
            int bp_idx;
            pd_patch_init_factory(&bp, 0);
            pd_patch_sanitize_name(bp.name, PD_PATCH_NAME_MAX, "BlueKit", "BlueKit");
            bp.category = PD_CAT_DRUMS;
            bp.slots[3].kind = 16; bp.slots[3].freq = 111.0f;
            memset(&bp.geo[3], 0, sizeof bp.geo[3]);
            bp.geo[3].width = 33.0f;
            bp.geo[3].height = 44.0f;
            bp.geo[3].depth = 33.0f;
            bp.geo[3].wallThickness = 5.0f;
            bp.geo[3].tension = 0.5f;
            bp.geo[3].damping = 0.5f;
            bp.geo[3].strikePos = 0.5f;
            bp.geo[3].material = 1;
            bp.geo[3].shape = 0;
            pd_patch_seal(&bp);
            if (ed->user_count >= ed->user_cap)
            {
                int nc = ed->user_cap ? ed->user_cap * 2 : 8;
                PDPatch *np = (PDPatch *)realloc(ed->user_presets, sizeof(PDPatch) * (size_t)nc);
                if (np) { ed->user_presets = np; ed->user_cap = nc; }
            }
            bp_idx = ed->user_count++;
            ed->user_presets[bp_idx] = bp;
            pd_editor_user_apply(ed, bp_idx);
            CHECK(pd_instance_design_get_slot(inst, 0, 3, &ds) && ds.kind == 16,
                  "blue preset installs its designed pad");
            pd_editor_set_program(ed, 0);   /* factory */
            CHECK(!pd_instance_design_get_slot(inst, 0, 3, &ds) || ds.kind == 0,
                  "factory switch clears blue designs");
            pd_editor_user_apply(ed, bp_idx);
            CHECK(pd_instance_design_get_slot(inst, 0, 3, &ds) && ds.kind == 16,
                  "blue preset restores its designed pad");
            pd_editor_user_remove(ed, bp_idx);
        }
    }

    /* ---- incoming MIDI flashes pads (fresh instance) ----
       Host note-ons (bypassing the editor's own audition path) must
       light the pad grid on the next tick. A fresh instance avoids
       ring pollution from the audition clicks above. */
    {
        PdInstance *inst2 = pd_instance_create();
        PdEditorHost host2;
        PdEditor *ed2;
        float outl[64], outr[64];
        PdMidiEvent ev[1];
        CHECK(inst2 != NULL, "flash-test instance created");
        memset(&host2, 0, sizeof host2);
        host2.set_param = host_set_param;
        host2.push_note = host_push_note;
        host2.all_notes_off = host_all_off;
        host2.grab_keyboard = host_grab;
        ed2 = pd_editor_create(inst2, &host2);
        CHECK(ed2 != NULL, "flash-test editor created");
        if (ed2)
        {
            /* Rock Kit pad 3 (index 2) answers layout note 86 */
            ev[0].frame = 0; ev[0].status = 0x90; ev[0].data1 = 86; ev[0].data2 = 110;
            pd_instance_process(inst2, outl, outr, 64, ev, 1);
            pd_editor_tick(ed2);
            /* flash is set to 12, then decayed to 11 by the same tick */
            CHECK(ed2->flash[2] >= 11, "host MIDI note 86 flashes pad 3");
            CHECK(ed2->flash[0] == 0 && ed2->flash[1] == 0, "only the played pad flashes");
            /* GM note 36 (bass drum) maps to pad 1 (index 0) on Rock Kit */
            memset(ed2->flash, 0, sizeof ed2->flash);
            ev[0].data1 = 36;
            pd_instance_process(inst2, outl, outr, 64, ev, 1);
            pd_editor_tick(ed2);
            CHECK(ed2->flash[0] >= 11, "GM note 36 flashes pad 1");
            pd_editor_destroy(ed2);
        }
        pd_instance_destroy(inst2);
    }

    pd_editor_destroy(ed);
    pd_instance_destroy(inst);

    if (failures) { printf("test_editor: %d failure(s)\n", failures); return 1; }
    printf("test_editor: PASS\n");
    return 0;
}
