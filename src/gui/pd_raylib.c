/*
 * pd_raylib.c - offscreen Raylib renderer (see pd_raylib.h).
 *
 * One hidden 16x16 Raylib window owns the GL context for the whole
 * process; editors refcount it. All editor drawing goes to a
 * RenderTexture sized to the framebuffer, read back (row-flipped)
 * into the caller's 0xAARRGGBB buffer each frame.
 */

#include <stdlib.h>
#include <string.h>

#include "pd_raylib.h"
#include "pd_font_ttf.h"

static int rl_refcount;
static int rl_ready;
static int rl_failed;          /* latched after a hard failure */
static RenderTexture2D rl_rt;
static int rl_rt_w, rl_rt_h;
static Font rl_font;           /* embedded Inter subset; id==0 -> default font */
static int rl_font_ok;
/* Per-cell GPU texture cache, keyed by source pointer. Must be cleared
   whenever the GL context is destroyed, or stale ids draw nothing. */
static const unsigned char *rl_tex_src[160];
static Texture2D rl_tex[160];
static int rl_tex_n;

static void rl_tex_clear(void)
{
    int i;
    for (i = 0; i < rl_tex_n; i++)
        if (rl_tex[i].id) UnloadTexture(rl_tex[i]);
    memset(rl_tex_src, 0, sizeof rl_tex_src);
    memset(rl_tex, 0, sizeof rl_tex);
    rl_tex_n = 0;
}

Color pd_raylib_color(uint32_t argb)
{
    Color c;
    c.r = (unsigned char)((argb >> 16) & 255);
    c.g = (unsigned char)((argb >> 8) & 255);
    c.b = (unsigned char)(argb & 255);
    c.a = (unsigned char)((argb >> 24) & 255);
    return c;
}

static int rl_ensure_init(void)
{
    const char *no_rl;
    SetTraceLogLevel(LOG_NONE);
    if (rl_ready) return 1;
    if (rl_failed) return 0;
    /* Escape hatch: PD_NO_RAYLIB=1 forces the software rasterizer
       (headless CI, hosts where GL creation is unwelcome, A/B tests). */
    no_rl = getenv("PD_NO_RAYLIB");
    if (no_rl && no_rl[0] && no_rl[0] != '0')
    {
        rl_failed = 1;
        return 0;
    }
    SetConfigFlags(FLAG_WINDOW_HIDDEN | FLAG_WINDOW_UNFOCUSED);
    InitWindow(16, 16, "Physical Drummer (offscreen)");
    if (!IsWindowReady())
    {
        rl_failed = 1;
        return 0;
    }
    rl_ready = 1;
    /* Embedded Inter subset (see pd_font_ttf.h). Loaded at 64px and
       scaled by DrawTextEx; falls back to the default font on failure. */
    {
        static int cps[320];
        int n = 0, cp;
        for (cp = 0x20; cp <= 0x7E; cp++) cps[n++] = cp;
        for (cp = 0xA0; cp <= 0xFF; cp++) cps[n++] = cp;
        {
            static const int extra[] = {
                0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026,
                0x25B2, 0x25B6, 0x25BC, 0x25C0, 0x25CF
            };
            int i;
            for (i = 0; i < (int)(sizeof extra / sizeof extra[0]) && n < 320; i++) cps[n++] = extra[i];
        }
        rl_font = LoadFontFromMemory(".ttf", PD_FONT_TTF, (int)PD_FONT_TTF_SIZE, 64, cps, n);
        rl_font_ok = rl_font.texture.id != 0;
        if (rl_font_ok)
        {
            /* The 64px atlas is downscaled to 11-17px UI text; mipmaps +
               trilinear filtering keep small sizes smooth and legible
               (point sampling made strokes thin and crunchy). */
            GenTextureMipmaps(&rl_font.texture);
            SetTextureFilter(rl_font.texture, TEXTURE_FILTER_TRILINEAR);
        }
    }
    return 1;
}

void pd_raylib_acquire(void)
{
    rl_refcount++;
    (void)rl_ensure_init();
}

void pd_raylib_release(void)
{
    if (rl_refcount > 0) rl_refcount--;
    if (rl_refcount == 0 && rl_ready)
    {
        rl_tex_clear();
        if (rl_font_ok) UnloadFont(rl_font);
        rl_font_ok = 0;
        memset(&rl_font, 0, sizeof rl_font);
        if (rl_rt.texture.id) UnloadRenderTexture(rl_rt);
        memset(&rl_rt, 0, sizeof rl_rt);
        rl_rt_w = rl_rt_h = 0;
        CloseWindow();
        rl_ready = 0;
        rl_failed = 0;         /* allow a later re-init attempt */
    }
}

int pd_raylib_ready(void)
{
    return rl_ready;
}

int pd_raylib_try_begin(int fb_w, int fb_h, float sx, float sy)
{
    (void)sx; (void)sy;
    if (fb_w <= 0 || fb_h <= 0) return 0;
    if (!rl_ensure_init()) return 0;
    if (!rl_rt.texture.id || rl_rt_w != fb_w || rl_rt_h != fb_h)
    {
        if (rl_rt.texture.id) UnloadRenderTexture(rl_rt);
        rl_rt = LoadRenderTexture(fb_w, fb_h);
        rl_rt_w = fb_w; rl_rt_h = fb_h;
        if (!rl_rt.texture.id)
        {
            rl_failed = 1;
            rl_ready = 0;
            return 0;
        }
    }
    BeginTextureMode(rl_rt);
    ClearBackground(pd_raylib_color(0xFF000000u));
    return 1;
}

void pd_raylib_end(uint32_t *pixels, int fb_w, int fb_h)
{
    Image img;
    const unsigned char *src;
    int x, y;
    EndTextureMode();
    if (!pixels || fb_w <= 0 || fb_h <= 0) return;
    img = LoadImageFromTexture(rl_rt.texture);
    if (!img.data)
    {
        /* Readback failed: latch off Raylib so later frames use the
           software rasterizer instead of presenting stale pixels. */
        rl_failed = 1;
        return;
    }
    /* GL texture rows are bottom-up; our framebuffer is top-down. */
    src = (const unsigned char *)img.data;
    for (y = 0; y < fb_h; y++)
    {
        const unsigned char *row = src + (size_t)(fb_h - 1 - y) * (size_t)fb_w * 4u;
        uint32_t *dst = pixels + (size_t)y * (size_t)fb_w;
        for (x = 0; x < fb_w; x++)
        {
            uint32_t r = row[(size_t)x * 4u + 0];
            uint32_t g = row[(size_t)x * 4u + 1];
            uint32_t b = row[(size_t)x * 4u + 2];
            dst[x] = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
    }
    UnloadImage(img);
}

float pd_raylib_measure_text(const char *s, float font_px)
{
    if (!rl_ready || !s || font_px <= 0.0f) return 0.0f;
    if (rl_font_ok) return MeasureTextEx(rl_font, s, font_px, 0.0f).x;
    /* The default font's advances exclude side padding; Raylib's own
       DrawText compensates with spacing = fontSize/10 (its baseSize).
       Mirror that here or glyphs overlap. */
    return MeasureTextEx(GetFontDefault(), s, font_px, font_px * 0.1f).x;
}

void pd_raylib_draw_image_48(float x_px, float y_px, float w_px, float h_px, const unsigned char *rgba48)
{
    int ci;
    Texture2D *slot = NULL;
    Image img;
    if (!rl_ready || !rgba48 || w_px <= 0.0f || h_px <= 0.0f) return;
    for (ci = 0; ci < rl_tex_n; ci++)
        if (rl_tex_src[ci] == rgba48) { slot = &rl_tex[ci]; break; }
    if (!slot && rl_tex_n < 160)
    {
        slot = &rl_tex[rl_tex_n];
        rl_tex_src[rl_tex_n] = rgba48;
        rl_tex_n++;
        img.data = (void *)rgba48;
        img.width = 48; img.height = 48; img.mipmaps = 1;
        img.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
        *slot = LoadTextureFromImage(img);
    }
    if (!slot || !slot->id) return;
    DrawTexturePro(*slot,
                   (Rectangle){ 0, 0, 48, 48 },
                   (Rectangle){ x_px, y_px, w_px, h_px },
                   (Vector2){ 0, 0 }, 0.0f, WHITE);
}

void pd_raylib_draw_text(float x_px, float y_baseline_px, float font_px, Color color, const char *s)
{
    float ascent;
    if (!rl_ready || !s || font_px <= 0.0f) return;
    /* Baseline -> DrawTextEx top conversion differs per font: the
       default bitmap font sits ~0.8em above its baseline, Inter's
       ascender box is ~0.92em. */
    ascent = rl_font_ok ? 0.92f : 0.8f;
    if (rl_font_ok)
        DrawTextEx(rl_font, s, (Vector2){ x_px, y_baseline_px - font_px * ascent }, font_px, 0.0f, color);
    else
        DrawTextEx(GetFontDefault(), s, (Vector2){ x_px, y_baseline_px - font_px * ascent }, font_px, font_px * 0.1f, color);
}
