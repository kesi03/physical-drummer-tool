#ifndef PD_RAYLIB_H
#define PD_RAYLIB_H

/*
 * pd_raylib.h - offscreen Raylib renderer for the editor.
 *
 * The plugin keeps its host-provided native window (CPLUG backends in
 * gui_win.c / gui_macos.c / gui_linux.c) for display and input, and uses
 * Raylib purely as the 2D drawing backend: a hidden Raylib window is
 * created once (refcounted by editor create/destroy), the editor is
 * drawn into a RenderTexture, and the pixels are read back into the
 * 0xAARRGGBB framebuffer the backends blit. If GL/window init fails
 * (headless CI, sandboxed host, ...), pd_raylib_try_begin() returns 0
 * and the caller falls back to the software rasterizer.
 */

#include <stdint.h>
#include "raylib.h"

/* Refcounted init/close. Called from pd_editor_create/destroy. */
void pd_raylib_acquire(void);
void pd_raylib_release(void);

/* 1 when the offscreen context is up. */
int pd_raylib_ready(void);

/* Begin drawing into a render texture of fb_w x fb_h (framebuffer
   pixels). sx/sy are the logical->framebuffer scales. Returns 1 when
   drawing proceeds via Raylib (pd_raylib_end must be called), else 0
   (caller uses the software rasterizer). */
int pd_raylib_try_begin(int fb_w, int fb_h, float sx, float sy);
void pd_raylib_end(uint32_t *pixels, int fb_w, int fb_h);

/* Convert our 0xAARRGGBB colors to Raylib Color. */
Color pd_raylib_color(uint32_t argb);

/* Cached 48x48 RGBA texture upload (invalidated with the GL context). */
void pd_raylib_draw_image_48(float x_px, float y_px, float w_px, float h_px, const unsigned char *rgba48);

/* Raylib-font text helpers (framebuffer-pixel space). The embedded
   Inter subset is used when loaded, else Raylib's default font.
   pd_raylib_draw_text takes a baseline y (editor convention). */
float pd_raylib_measure_text(const char *s, float font_px);
void pd_raylib_draw_text(float x_px, float y_baseline_px, float font_px, Color color, const char *s);

#endif
