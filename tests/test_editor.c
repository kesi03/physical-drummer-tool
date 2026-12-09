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
#include "pd_patch.h"

static int failures;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s (line %d)\n", msg, __LINE__); failures++; } } while (0)

static int grab_count;
static int grab_last;

static void host_set_param(void *ud, int id, float v) { (void)ud; (void)id; (void)v; }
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
    check_map(0, 128 + ('A' - '0'), 'A', 1, "Steinberg ascii-virt letter");
    check_map(0, 128 + ('7' - '0'), '7', 1, "Steinberg ascii-virt digit");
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
    check_map(0, 65, 'A', 1, "Windows VK letter fallback");
    check_map(0, 53, '5', 1, "Windows VK digit fallback");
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

    /* ---- click into Name field (96,32,330,26 -> centre 200,45) ---- */
    grabs_before = grab_count;
    mouse_click(ed, 200, 45);
    CHECK(pd_editor_has_text_focus(ed), "clicking Name field focuses it");
    CHECK(grab_count > grabs_before && grab_last == 1, "click grabs OS keyboard focus");

    pd_editor_char(ed, 'X');
    pd_editor_char(ed, 'Y');
    pd_editor_char(ed, 'Z');
    CHECK(name_ends_with(inst, "XYZ"), "typed chars land in patch name (live commit)");

    /* ---- re-click while already focused must re-grab ---- */
    grabs_before = grab_count;
    mouse_click(ed, 210, 45);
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

    /* ---- Copy preset dialog: autofocus + typed name wins ---- */
    mouse_click(ed, 498, 109);   /* Copy preset button */
    CHECK(pd_editor_has_text_focus(ed), "copy dialog autofocuses its name field");
    pd_editor_char(ed, '!');
    mouse_click(ed, 410, 348);   /* dialog Copy/confirm button */
    CHECK(name_ends_with(inst, "Copy!"), "copied preset takes the dialog name");

    pd_editor_destroy(ed);
    pd_instance_destroy(inst);

    if (failures) { printf("test_editor: %d failure(s)\n", failures); return 1; }
    printf("test_editor: PASS\n");
    return 0;
}
