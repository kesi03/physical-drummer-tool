#ifndef PD_EDITOR_H
#define PD_EDITOR_H

/*
 * pd_editor.h - the Physical Drummer editor, drawn into a 32-bit
 * framebuffer (0xAARRGGBB). Rendering is via Raylib offscreen
 * (src/gui/pd_raylib.c) with a software-rasterizer fallback (baked
 * bitmap font); both share the widget/layout code in
 * pd_editor_draw.c. One implementation for Windows, macOS and Linux;
 * the platform backends (src/gui/) blit the framebuffer and forward
 * input events here.
 *
 * Coordinates passed to mouse/motion are framebuffer pixels; the editor
 * maps them onto its logical 880x640 layout.
 */

#include <stdint.h>

#include "pd_instance.h"

typedef struct PdEditor PdEditor;

typedef struct PdEditorHost
{
    /* GUI -> host parameter path (instance + host automation). */
    void (*set_param)(void *ud, int id, float value);
    /* GUI audition note (velocity 0 = off). */
    void (*push_note)(void *ud, int note, int velocity);
    /* Panic: stop everything (may be NULL). */
    void (*all_notes_off)(void *ud);
    /* Grab/release OS keyboard focus (may be NULL). Called when a text
       field gains focus (grab=1) and on blur (grab=0) so keystrokes
       reach the editor in hosts that only deliver keys to the focused
       child window (CPLUG's VST3 view drops onKeyDown/onKeyUp). */
    void (*grab_keyboard)(void *ud, int grab);
    void *ud;
} PdEditorHost;

/* Special key codes (above the printable unicode range). */
enum
{
    PD_KEY_HOME = 1000,
    PD_KEY_END,
    PD_KEY_LEFT,
    PD_KEY_RIGHT,
    PD_KEY_UP,
    PD_KEY_DOWN,
    PD_KEY_PAGEUP,
    PD_KEY_PAGEDOWN,
    PD_KEY_DELETE
};

PdEditor *pd_editor_create(PdInstance *inst, const PdEditorHost *host);
void      pd_editor_destroy(PdEditor *ed);

void pd_editor_resize(PdEditor *ed, int fb_width, int fb_height);

/* Draw the whole editor into pixels (fb_width * fb_height, 0xAARRGGBB).
   Returns nothing; the buffer from the last resize is used. */
void pd_editor_draw(PdEditor *ed, uint32_t *pixels, int fb_width, int fb_height);

/* Input (framebuffer pixel coordinates). */
void pd_editor_mouse(PdEditor *ed, int x, int y, int button, int down);
void pd_editor_motion(PdEditor *ed, int x, int y);
void pd_editor_scroll(PdEditor *ed, int x, int y, int delta_lines);
/* code: unicode codepoint for printable keys, PD_KEY_* or 8/9/10/13/27
   for special keys. down=1 press, 0 release. */
void pd_editor_key(PdEditor *ed, int code, int down);
/* Character input for text fields (from WM_CHAR / insertText / XLookupString). */
void pd_editor_char(PdEditor *ed, int unicode);

/* 1 while a text field has editor focus (backends use this to re-grab
   OS keyboard focus on mouse activity; some hosts steal it back). */
int pd_editor_has_text_focus(PdEditor *ed);

/* Map a VST3 IPlugView key event (Steinberg VirtualKeyCodes) onto an
   editor key code: returns the pd_editor_key() code, or -1 when the
   event is not one we consume, and sets *is_char when `code` is also a
   printable character to feed pd_editor_char(). Accepts every encoding
   hosts use in practice: unicode `key_char`, Steinberg ASCII virtual
   codes (>=128) and specials (keycodes.h), and raw Windows VK codes
   as a fallback when key_char is 0. */
int pd_editor_map_vst3_key(int key_char, int key_code, int *is_char);

/* Periodic tick (~30 Hz): animations. Returns 1 when a redraw is due. */
int pd_editor_tick(PdEditor *ed);

/* The instance changed outside the editor (patch import via state load,
   host program change): refresh cached names/slots. */
void pd_editor_refresh(PdEditor *ed);

#endif
