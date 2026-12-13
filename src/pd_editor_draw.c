/*
 * pd_editor_draw.c - software rasterizer (rects, rounded rects, bitmap
 * text) and the editor layout, drawn into a 0xAARRGGBB framebuffer.
 * All coordinates here are logical (880x640) unless suffixed _fb.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pd_editor_internal.h"
#include "pd_phys_presets.h"
#include "gui/pd_font.h"
#include "gui/pd_raylib.h"
#include "gui/pd_sprite_kit.h"
#include "gui/pd_sprite_perc.h"
#include "gui/pd_sprite_gm.h"

#define COL(r, g, b) pd_rgb(r, g, b)
static const uint32_t C_BG       = 0xFF17191D;
static const uint32_t C_PANEL    = 0xFF21252B;
static const uint32_t C_PANEL2   = 0xFF272C34;
static const uint32_t C_EDGE     = 0xFF3C434E;
static const uint32_t C_TEXT     = 0xFFE9E6E0;
static const uint32_t C_DIM      = 0xFF9AA3AD;
static const uint32_t C_FAINT    = 0xFF68727F;
static const uint32_t C_ACCENT   = 0xFFE08A2E;
static const uint32_t C_ACCENT_BG= 0xFF4A3820;
static const uint32_t C_TRACK    = 0xFF363D47;
static const uint32_t C_BTN      = 0xFF303742;
static const uint32_t C_BTN_HOV  = 0xFF3B4452;
static const uint32_t C_USER     = 0xFF2E6BD4;   /* imported preset blue */
static const uint32_t C_USER_HOV = 0xFF4A84E8;
static const uint32_t C_WHITE    = 0xFFFFFFFF;

/* palette fixups (kept as literals to avoid overload) */

/* ---- rasterizer ------------------------------------------------------------ */

uint32_t pd_rgb(int r, int g, int b)
{
    return 0xFF000000u | ((uint32_t)(r & 255) << 16) | ((uint32_t)(g & 255) << 8) | (uint32_t)(b & 255);
}

uint32_t pd_rgba(int r, int g, int b, int a)
{
    return ((uint32_t)(a & 255) << 24) | ((uint32_t)(r & 255) << 16) | ((uint32_t)(g & 255) << 8) | (uint32_t)(b & 255);
}

/* Text-measure state for the active renderer (set per-draw). */
static int g_rl_text;
static float g_rl_sx = 1.0f, g_rl_sy = 1.0f;

void pd_fb_blend_pixel(PdFB *fb, int x, int y, uint32_t color, float alpha)
{
    uint32_t dst, r, g, b, sr, sg, sb;
    if (fb->raylib)
    {
        Color c = pd_raylib_color(color);
        c.a = (unsigned char)(c.a * (alpha > 1.0f ? 1.0f : alpha));
        if (x >= 0 && y >= 0 && x < fb->w && y < fb->h) DrawPixel(x, y, c);
        return;
    }
    if (x < 0 || y < 0 || x >= fb->w || y >= fb->h || alpha <= 0.0f) return;
    if (alpha > 1.0f) alpha = 1.0f;
    dst = fb->px[y * fb->w + x];
    sr = (color >> 16) & 255; sg = (color >> 8) & 255; sb = color & 255;
    r = (uint32_t)(sr * alpha + ((dst >> 16) & 255) * (1.0f - alpha) + 0.5f);
    g = (uint32_t)(sg * alpha + ((dst >> 8) & 255) * (1.0f - alpha) + 0.5f);
    b = (uint32_t)(sb * alpha + (dst & 255) * (1.0f - alpha) + 0.5f);
    fb->px[y * fb->w + x] = 0xFF000000u | (r << 16) | (g << 8) | b;
}

static void fb_fill_px(PdFB *fb, int x0, int y0, int x1, int y1, uint32_t color)
{
    int x, y;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > fb->w) x1 = fb->w;
    if (y1 > fb->h) y1 = fb->h;
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++)
            fb->px[y * fb->w + x] = color;
}

void pd_fb_fill(PdFB *fb, PdRect r, uint32_t color)
{
    if (fb->raylib)
    {
        DrawRectangleRec((Rectangle){ r.x * fb->sx, r.y * fb->sy, r.w * fb->sx, r.h * fb->sy },
                         pd_raylib_color(color));
        return;
    }
    fb_fill_px(fb,
        (int)floorf(r.x * fb->sx), (int)floorf(r.y * fb->sy),
        (int)ceilf((r.x + r.w) * fb->sx), (int)ceilf((r.y + r.h) * fb->sy),
        color);
}

static float rr_sd(float px, float py, float cx, float cy, float hx, float hy, float rad)
{
    float qx = fabsf(px - cx) - (hx - rad);
    float qy = fabsf(py - cy) - (hy - rad);
    float ox = qx > 0 ? qx : 0.0f;
    float oy = qy > 0 ? qy : 0.0f;
    float outside = sqrtf(ox * ox + oy * oy);
    float inside = (qx > qy ? qx : qy);
    if (inside > 0) inside = 0;
    return outside + inside - rad;
}

static void fb_round_common(PdFB *fb, PdRect r, float rad, float border_w, uint32_t color, int do_border)
{
    float x0 = r.x * fb->sx, y0 = r.y * fb->sy;
    float x1 = (r.x + r.w) * fb->sx, y1 = (r.y + r.h) * fb->sy;
    float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
    float hx = (x1 - x0) * 0.5f, hy = (y1 - y0) * 0.5f;
    float rad_fb = rad * ((fb->sx + fb->sy) * 0.5f);
    float bw_fb = border_w * ((fb->sx + fb->sy) * 0.5f);
    int ix0 = (int)floorf(x0), iy0 = (int)floorf(y0);
    int ix1 = (int)ceilf(x1), iy1 = (int)ceilf(y1);
    int x, y, sx, sy;
    if (ix0 < 0) ix0 = 0;
    if (iy0 < 0) iy0 = 0;
    if (ix1 > fb->w) ix1 = fb->w;
    if (iy1 > fb->h) iy1 = fb->h;
    for (y = iy0; y < iy1; y++)
    {
        for (x = ix0; x < ix1; x++)
        {
            int inside = 0;
            for (sy = 0; sy < 2; sy++)
            {
                for (sx = 0; sx < 2; sx++)
                {
                    float px = x + 0.25f + sx * 0.5f;
                    float py = y + 0.25f + sy * 0.5f;
                    float sd = rr_sd(px, py, cx, cy, hx, hy, rad_fb);
                    if (!do_border)
                    {
                        if (sd <= 0) inside++;
                    }
                    else
                    {
                        if (sd <= 0 && sd > -bw_fb) inside++;
                    }
                }
            }
            if (inside) pd_fb_blend_pixel(fb, x, y, color, inside * 0.25f);
        }
    }
}

static float rl_roundness(PdRect r, float rad)
{
    float mn = r.w < r.h ? r.w : r.h;
    float rn = mn > 0.0f ? rad / mn : 0.0f;
    return rn > 0.5f ? 0.5f : (rn < 0.0f ? 0.0f : rn);
}

void pd_fb_fill_round(PdFB *fb, PdRect r, float rad, uint32_t color)
{
    if (fb->raylib)
    {
        DrawRectangleRounded((Rectangle){ r.x * fb->sx, r.y * fb->sy, r.w * fb->sx, r.h * fb->sy },
                             rl_roundness(r, rad), 12, pd_raylib_color(color));
        return;
    }
    fb_round_common(fb, r, rad, 0, color, 0);
}

void pd_fb_border_round(PdFB *fb, PdRect r, float rad, float width, uint32_t color)
{
    if (fb->raylib)
    {
        DrawRectangleRoundedLinesEx((Rectangle){ r.x * fb->sx, r.y * fb->sy, r.w * fb->sx, r.h * fb->sy },
                                    rl_roundness(r, rad), 12, width * (fb->sx + fb->sy) * 0.5f,
                                    pd_raylib_color(color));
        return;
    }
    fb_round_common(fb, r, rad, width, color, 1);
}

void pd_fb_border(PdFB *fb, PdRect r, float width, uint32_t color)
{
    float w = width;
    pd_fb_fill(fb, (PdRect){ r.x, r.y, r.w, w }, color);
    pd_fb_fill(fb, (PdRect){ r.x, r.y + r.h - w, r.w, w }, color);
    pd_fb_fill(fb, (PdRect){ r.x, r.y, w, r.h }, color);
    pd_fb_fill(fb, (PdRect){ r.x + r.w - w, r.y, w, r.h }, color);
}

/* ---- shape primitives (knobs, 3D pads) --------------------------------------- */

static uint32_t lerp_color(uint32_t a, uint32_t b, float t)
{
    int aa, ar, ag, ab, ba, br, bg, bb;
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    aa = (int)((a >> 24) & 255); ar = (int)((a >> 16) & 255); ag = (int)((a >> 8) & 255); ab = (int)(a & 255);
    ba = (int)((b >> 24) & 255); br = (int)((b >> 16) & 255); bg = (int)((b >> 8) & 255); bb = (int)(b & 255);
    return ((uint32_t)(aa + (ba - aa) * t + 0.5f) << 24) |
           ((uint32_t)(ar + (br - ar) * t + 0.5f) << 16) |
           ((uint32_t)(ag + (bg - ag) * t + 0.5f) << 8) |
           (uint32_t)(ab + (bb - ab) * t + 0.5f);
}

/* Stamp one framebuffer pixel, honoring the color's alpha (software). */
static void fb_stamp(PdFB *fb, int x, int y, uint32_t color)
{
    float a = (float)((color >> 24) & 255) / 255.0f;
    if (a >= 0.999f)
    {
        if (x >= 0 && y >= 0 && x < fb->w && y < fb->h)
            fb->px[y * fb->w + x] = 0xFF000000u | (color & 0x00FFFFFFu);
    }
    else if (a > 0.0f)
        pd_fb_blend_pixel(fb, x, y, color, a);
}

void pd_fb_circle(PdFB *fb, float cx, float cy, float r, uint32_t color)
{
    float avg = (fb->sx + fb->sy) * 0.5f;
    int x0, x1, y0, y1, x, y;
    if (fb->raylib)
    {
        DrawCircleV((Vector2){ cx * fb->sx, cy * fb->sy }, r * avg, pd_raylib_color(color));
        return;
    }
    x0 = (int)floorf((cx - r) * fb->sx); x1 = (int)ceilf((cx + r) * fb->sx);
    y0 = (int)floorf((cy - r) * fb->sy); y1 = (int)ceilf((cy + r) * fb->sy);
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++)
        {
            float lx = (x + 0.5f) / fb->sx - cx;
            float ly = (y + 0.5f) / fb->sy - cy;
            if (lx * lx + ly * ly <= r * r) fb_stamp(fb, x, y, color);
        }
}

void pd_fb_ring(PdFB *fb, float cx, float cy, float r, float width, uint32_t color)
{
    float avg = (fb->sx + fb->sy) * 0.5f;
    float ro = r + width * 0.5f, ri = r - width * 0.5f;
    int x0, x1, y0, y1, x, y;
    if (fb->raylib)
    {
        DrawRing((Vector2){ cx * fb->sx, cy * fb->sy }, ri * avg, ro * avg, 0.0f, 360.0f, 48,
                 pd_raylib_color(color));
        return;
    }
    if (ri < 0.0f) ri = 0.0f;
    x0 = (int)floorf((cx - ro) * fb->sx); x1 = (int)ceilf((cx + ro) * fb->sx);
    y0 = (int)floorf((cy - ro) * fb->sy); y1 = (int)ceilf((cy + ro) * fb->sy);
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++)
        {
            float lx = (x + 0.5f) / fb->sx - cx;
            float ly = (y + 0.5f) / fb->sy - cy;
            float d2 = lx * lx + ly * ly;
            if (d2 >= ri * ri && d2 <= ro * ro) fb_stamp(fb, x, y, color);
        }
}

/* Annulus sector; angles are screen-clockwise degrees (0 = +x, 90 = +y),
   sweep a0..a1 with a1 > a0 (a1-a0 <= 360). Degenerate r0=0 draws a pie. */
void pd_fb_sector(PdFB *fb, float cx, float cy, float r0, float r1, float a0, float a1, uint32_t color)
{
    float avg = (fb->sx + fb->sy) * 0.5f;
    float sweep = a1 - a0;
    int x0, x1, y0, y1, x, y;
    if (fb->raylib)
    {
        if (r0 <= 0.001f)
            DrawCircleSector((Vector2){ cx * fb->sx, cy * fb->sy }, r1 * avg, a0, a1, 48,
                             pd_raylib_color(color));
        else
            DrawRing((Vector2){ cx * fb->sx, cy * fb->sy }, r0 * avg, r1 * avg, a0, a1, 48,
                     pd_raylib_color(color));
        return;
    }
    if (sweep <= 0.0f || r1 <= 0.0f) return;
    x0 = (int)floorf((cx - r1) * fb->sx); x1 = (int)ceilf((cx + r1) * fb->sx);
    y0 = (int)floorf((cy - r1) * fb->sy); y1 = (int)ceilf((cy + r1) * fb->sy);
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++)
        {
            float lx = (x + 0.5f) / fb->sx - cx;
            float ly = (y + 0.5f) / fb->sy - cy;
            float d2 = lx * lx + ly * ly;
            float ang, rel;
            if (d2 < r0 * r0 || d2 > r1 * r1) continue;
            ang = atan2f(ly, lx) * 57.29577951308232f;
            rel = fmodf(ang - a0, 360.0f);
            if (rel < 0.0f) rel += 360.0f;
            if (rel <= sweep) fb_stamp(fb, x, y, color);
        }
}

void pd_fb_line(PdFB *fb, float x1, float y1, float x2, float y2, float width, uint32_t color)
{
    float avg = (fb->sx + fb->sy) * 0.5f;
    float dx = x2 - x1, dy = y2 - y1;
    float len = sqrtf(dx * dx + dy * dy);
    int n, i;
    if (fb->raylib)
    {
        DrawLineEx((Vector2){ x1 * fb->sx, y1 * fb->sy }, (Vector2){ x2 * fb->sx, y2 * fb->sy },
                   width * avg, pd_raylib_color(color));
        return;
    }
    n = (int)ceilf(len * avg * 2.0f);
    if (n < 1) n = 1;
    for (i = 0; i <= n; i++)
    {
        float t = (float)i / (float)n;
        pd_fb_circle(fb, x1 + dx * t, y1 + dy * t, width * 0.5f, color);
    }
}

void pd_fb_fill_round_gradient(PdFB *fb, PdRect r, float rad, uint32_t top, uint32_t bottom)
{
    float R = rad;
    if (R > r.w * 0.5f) R = r.w * 0.5f;
    if (R > r.h * 0.5f) R = r.h * 0.5f;
    if (R < 0.0f) R = 0.0f;
    if (fb->raylib)
    {
        int iy0 = (int)floorf(r.y * fb->sy), iy1 = (int)ceilf((r.y + r.h) * fb->sy);
        int iy;
        for (iy = iy0; iy < iy1; iy++)
        {
            float ly = (iy + 0.5f) / fb->sy;
            float t = r.h > 0.0f ? (ly - r.y) / r.h : 0.0f;
            float inset = 0.0f;
            int ix0, ix1;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            if (ly < r.y + R) { float dy = (r.y + R) - ly; float q = R * R - dy * dy; inset = q > 0 ? R - sqrtf(q) : R; }
            else if (ly > r.y + r.h - R) { float dy = ly - (r.y + r.h - R); float q = R * R - dy * dy; inset = q > 0 ? R - sqrtf(q) : R; }
            ix0 = (int)floorf((r.x + inset) * fb->sx);
            ix1 = (int)ceilf((r.x + r.w - inset) * fb->sx);
            if (ix1 > ix0) DrawRectangle(ix0, iy, ix1 - ix0, 1, pd_raylib_color(lerp_color(top, bottom, t)));
        }
        return;
    }
    {
        float x0 = r.x * fb->sx, y0 = r.y * fb->sy;
        float x1 = (r.x + r.w) * fb->sx, y1 = (r.y + r.h) * fb->sy;
        float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
        float hx = (x1 - x0) * 0.5f, hy = (y1 - y0) * 0.5f;
        float rad_fb = R * ((fb->sx + fb->sy) * 0.5f);
        int ix0 = (int)floorf(x0), iy0 = (int)floorf(y0);
        int ix1 = (int)ceilf(x1), iy1 = (int)ceilf(y1);
        int x, y, sx2, sy2;
        if (ix0 < 0) ix0 = 0;
        if (iy0 < 0) iy0 = 0;
        if (ix1 > fb->w) ix1 = fb->w;
        if (iy1 > fb->h) iy1 = fb->h;
        for (y = iy0; y < iy1; y++)
        {
            float ly = (y + 0.5f) / fb->sy;
            float t = r.h > 0.0f ? (ly - r.y) / r.h : 0.0f;
            uint32_t col = lerp_color(top, bottom, t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t));
            for (x = ix0; x < ix1; x++)
            {
                int inside = 0;
                for (sy2 = 0; sy2 < 2; sy2++)
                    for (sx2 = 0; sx2 < 2; sx2++)
                    {
                        float px = x + 0.25f + sx2 * 0.5f;
                        float py = y + 0.25f + sy2 * 0.5f;
                        if (rr_sd(px, py, cx, cy, hx, hy, rad_fb) <= 0) inside++;
                    }
                if (inside) pd_fb_blend_pixel(fb, x, y, col, inside * 0.25f);
            }
        }
    }
}

void pd_fb_circle_gradient(PdFB *fb, float cx, float cy, float r, uint32_t top, uint32_t bottom)
{
    int x0, x1, y0, y1, x, y;
    if (r <= 0.0f) return;
    if (fb->raylib)
    {
        int iy;
        y0 = (int)floorf((cy - r) * fb->sy);
        y1 = (int)ceilf((cy + r) * fb->sy);
        for (iy = y0; iy < y1; iy++)
        {
            float ly = (iy + 0.5f) / fb->sy;
            float dy = ly - cy;
            float hw2 = r * r - dy * dy;
            float hw, t;
            int ix0, ix1;
            if (hw2 <= 0.0f) continue;
            hw = sqrtf(hw2);
            t = (ly - (cy - r)) / (2.0f * r);
            ix0 = (int)floorf((cx - hw) * fb->sx);
            ix1 = (int)ceilf((cx + hw) * fb->sx);
            if (ix1 > ix0) DrawRectangle(ix0, iy, ix1 - ix0, 1, pd_raylib_color(lerp_color(top, bottom, t)));
        }
        return;
    }
    x0 = (int)floorf((cx - r) * fb->sx); x1 = (int)ceilf((cx + r) * fb->sx);
    y0 = (int)floorf((cy - r) * fb->sy); y1 = (int)ceilf((cy + r) * fb->sy);
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++)
        {
            float lx = (x + 0.5f) / fb->sx - cx;
            float ly = (y + 0.5f) / fb->sy - cy;
            if (lx * lx + ly * ly <= r * r)
            {
                float t = (ly + r) / (2.0f * r);
                fb_stamp(fb, x, y, lerp_color(top, bottom, t));
            }
        }
}

void pd_fb_image(PdFB *fb, float x, float y, float w, float h, const unsigned char *rgba48)
{
    int sx0, sy0, sx1, sy1, ix, iy;
    if (!rgba48 || w <= 0.0f || h <= 0.0f) return;
    sx0 = (int)floorf(x * fb->sx); sx1 = (int)ceilf((x + w) * fb->sx);
    sy0 = (int)floorf(y * fb->sy); sy1 = (int)ceilf((y + h) * fb->sy);
    if (sx0 < 0) sx0 = 0;
    if (sy0 < 0) sy0 = 0;
    if (sx1 > fb->w) sx1 = fb->w;
    if (sy1 > fb->h) sy1 = fb->h;
    if (fb->raylib)
    {
        /* texture cache lives in the Raylib backend so it is invalidated
           with the GL context (window close/reopen) */
        pd_raylib_draw_image_48(x * fb->sx, y * fb->sy, w * fb->sx, h * fb->sy, rgba48);
        return;
    }
    for (iy = sy0; iy < sy1; iy++)
    {
        float v = ((iy + 0.5f) / fb->sy - y) / h;
        int ty = (int)(v * 48.0f);
        if (ty < 0) ty = 0;
        if (ty > 47) ty = 47;
        for (ix = sx0; ix < sx1; ix++)
        {
            float u = ((ix + 0.5f) / fb->sx - x) / w;
            int tx = (int)(u * 48.0f);
            const unsigned char *sp;
            uint32_t c;
            float a;
            if (tx < 0) tx = 0;
            if (tx > 47) tx = 47;
            sp = rgba48 + ((size_t)ty * 48u + (size_t)tx) * 4u;
            a = (float)sp[3] / 255.0f;
            if (a <= 0.001f) continue;
            /* match the cell's dark background into the pad body so the
               image blends instead of showing a black box */
            {
                uint32_t sr = sp[0], sg = sp[1], sb = sp[2];
                uint32_t dr = 43, dg = 48, db = 55;   /* pad body mid tone */
                float wgt = a;
                uint32_t rr = (uint32_t)(sr * wgt + dr * (1.0f - wgt) + 0.5f);
                uint32_t gg = (uint32_t)(sg * wgt + dg * (1.0f - wgt) + 0.5f);
                uint32_t bb = (uint32_t)(sb * wgt + db * (1.0f - wgt) + 0.5f);
                fb_stamp(fb, ix, iy, 0xFF000000u | (rr << 16) | (gg << 8) | bb);
            }
        }
    }
}

/* Pad -> sprite cell. Program ids are the engine enum (pd_program):
   0 Rock, 1 Jazz, 2 Brush -> kit row (0..15);
   3 Latin, 4 Wood, 5 Metal, 6 Salsa, 7 Orchestral, 16 Folk ->
   percussion rows latin 16..31, wood 32..47, salsa 48..63,
   metal 64..79, orch 80..95, folk 96..111 (file order in
   pd_sprite_perc.h). */
int pd_editor_pad_sprite_index(int program, int pad)
{
    if (pad < 0 || pad > 15) return -1;
    switch (program)
    {
    case 0: case 1: case 2: return pad;        /* rock/jazz/brush -> kit */
    case 3: return 16 + pad;                    /* latin */
    case 4: return 32 + pad;                    /* wood */
    case 5: return 64 + pad;                    /* metal */
    case 6: return 48 + pad;                    /* salsa */
    case 7: return 80 + pad;                    /* orchestral */
    case 16: return 96 + pad;                   /* folk */
    default: return -1;
    }
}

/* GM note -> cell in pd_sprite_gm.h (file order: gm-35 .. gm-81, with
   gm-56b after gm-56 before gm-57: index = note-35, except notes
   57..81 shift one later slot). */
int pd_editor_gm_sprite_index(int program, int note)
{
    (void)program;
    if (note < 35 || note > 81) return -1;
    return (note - 35) + (note >= 57 ? 1 : 0);
}

static const unsigned char *pd_sprite_cell(int idx)
{
    if (idx < 0) return NULL;
    if (idx >= 200)
    {
        int gi = idx - 200;
        if (gi >= 0 && gi < PD_SPRITE_GM_COUNT) return PD_SPRITE_GM_RGBA[gi];
        return NULL;
    }
    if (idx < PD_SPRITE_COUNT) return PD_SPRITE_RGBA[idx];
    idx -= PD_SPRITE_COUNT;
    if (idx >= 0 && idx < PD_SPRITE_PERC_COUNT) return PD_SPRITE_PERC_RGBA[idx];
    return NULL;
}

static const unsigned char *pd_pad_sprite_cell(PdEditor *ed, int prog, int pad)
{
    int inst = pd_editor_pad_inst(ed, pad);
    if (inst >= 0)
    {
        const unsigned char *c = pd_sprite_cell(pd_editor_inst_sprite(inst));
        if (c) return c;
    }
    return pd_sprite_cell(pd_editor_pad_sprite_index(prog, pad));
}

static const unsigned char *pd_gm_sprite_cell(int idx)
{
    if (idx < 0 || idx >= PD_SPRITE_GM_COUNT) return NULL;
    return PD_SPRITE_GM_RGBA[idx];
}

/* ---- text ------------------------------------------------------------------ */

static const PdGlyph *glyph_for(uint32_t cp)
{
    int lo = 0, hi = PD_FONT_GLYPH_COUNT - 1;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        if (pd_font_glyphs[mid].cp == cp) return &pd_font_glyphs[mid];
        if (pd_font_glyphs[mid].cp < cp) lo = mid + 1;
        else hi = mid - 1;
    }
    /* fallback '?' */
    {
        int i;
        for (i = 0; i < PD_FONT_GLYPH_COUNT; i++)
            if (pd_font_glyphs[i].cp == '?') return &pd_font_glyphs[i];
    }
    return NULL;
}

static uint32_t utf8_next(const char **sp)
{
    const unsigned char *s = (const unsigned char *)*sp;
    uint32_t cp;
    int n;
    if (!s[0]) return 0;
    if (s[0] < 0x80) { *sp += 1; return s[0]; }
    if ((s[0] & 0xE0) == 0xC0) { cp = s[0] & 0x1F; n = 2; }
    else if ((s[0] & 0xF0) == 0xE0) { cp = s[0] & 0x0F; n = 3; }
    else if ((s[0] & 0xF8) == 0xF0) { cp = s[0] & 0x07; n = 4; }
    else { *sp += 1; return '?'; }
    if (!s[1] || !s[2] || (n == 4 && !s[3])) { *sp += 1; return '?'; }
    *sp += n;
    if (n == 2) return ((uint32_t)(s[0] & 0x1F) << 6) | (s[1] & 63);
    if (n == 3) return ((uint32_t)(s[0] & 0x0F) << 12) | ((uint32_t)(s[1] & 63) << 6) | (s[2] & 63);
    return ((uint32_t)(s[0] & 0x07) << 18) | ((uint32_t)(s[1] & 63) << 12) |
           ((uint32_t)(s[2] & 63) << 6) | (s[3] & 63);
}

/* Raylib's default font is ASCII; map the editor's typographic glyphs
   onto ASCII stand-ins so measure and draw agree. */
static void sanitize_rl_text(char *dst, int dst_max, const char *s)
{
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    int n = 0;
    if (dst_max <= 0) return;
    while (*p && n < dst_max - 1)
    {
        unsigned char c = *p;
        if (c < 0x80)
        {
            dst[n++] = (char)((c == '\t' || c == '\n' || c == '\r') ? ' ' : (char)c);
            p++;
            continue;
        }
        {
            int len = (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
            uint32_t cp = 0;
            int i, ok = len > 0;
            char rep = '?';
            if (ok)
            {
                cp = (uint32_t)(c & (len == 2 ? 0x1F : len == 3 ? 0x0F : 0x07));
                for (i = 1; i < len; i++)
                {
                    if (!p[i]) { ok = 0; break; }
                    cp = (cp << 6) | (uint32_t)(p[i] & 63);
                }
            }
            if (!ok) { dst[n++] = '?'; p++; continue; }
            switch (cp)
            {
            case 0x00B7: rep = '.'; break;   /* middle dot */
            case 0x2022: rep = '*'; break;   /* bullet */
            case 0x25CF: rep = '*'; break;   /* black circle */
            case 0x25BC: rep = 'v'; break;   /* down triangle */
            case 0x25C0: rep = '<'; break;   /* left triangle */
            case 0x25B6: rep = '>'; break;   /* right triangle */
            case 0x2013: case 0x2014: rep = '-'; break;
            default: rep = '?'; break;
            }
            dst[n++] = rep;
            p += len;
        }
    }
    dst[n] = 0;
}

float pd_text_width(const char *s, float size)
{
    if (g_rl_text)
    {
        char buf[1024];
        float avg = (g_rl_sx + g_rl_sy) * 0.5f;
        if (avg <= 0.0f) avg = 1.0f;
        sanitize_rl_text(buf, (int)sizeof buf, s);
        return pd_raylib_measure_text(buf, size * avg) / avg;
    }
    {
    float scale = size / (float)PD_FONT_EM;
    float w = 0.0f;
    uint32_t cp;
    if (!s) return 0.0f;
    while ((cp = utf8_next(&s)) != 0)
    {
        const PdGlyph *g = glyph_for(cp);
        if (g) w += (float)g->adv100 * 0.01f * scale;
    }
    return w;
    }
}

void pd_fb_text(PdFB *fb, float x, float y_baseline, float size, uint32_t color, const char *s)
{
    if (fb->raylib)
    {
        char buf[1024];
        float avg = (fb->sx + fb->sy) * 0.5f;
        float font_px = size * avg;
        sanitize_rl_text(buf, (int)sizeof buf, s);
        pd_raylib_draw_text(x * fb->sx, y_baseline * fb->sy, font_px,
                            pd_raylib_color(color), buf);
        return;
    }
    {
    float s_avg = (fb->sx + fb->sy) * 0.5f;
    float scale = (size * s_avg) / (float)PD_FONT_EM;
    float pen_x = x * fb->sx;
    float base_y = y_baseline * fb->sy;
    const char *p = s ? s : "";
    uint32_t cp;
    while ((cp = utf8_next(&p)) != 0)
    {
        const PdGlyph *g = glyph_for(cp);
        if (!g) continue;
        if (g->w && g->h)
        {
            float dx0 = pen_x + (float)g->dx * scale;
            float dy0 = base_y + (float)g->dy * scale;
            float dw = (float)g->w * scale;
            float dh = (float)g->h * scale;
            int ix0 = (int)floorf(dx0), iy0 = (int)floorf(dy0);
            int ix1 = (int)ceilf(dx0 + dw), iy1 = (int)ceilf(dy0 + dh);
            int ix, iy;
            for (iy = iy0; iy < iy1; iy++)
            {
                for (ix = ix0; ix < ix1; ix++)
                {
                    float cov = 0.0f;
                    int subs = scale < 1.2f ? 4 : 1;
                    int si;
                    for (si = 0; si < subs; si++)
                    {
                        float fx = subs == 4 ? (ix + 0.25f + (si & 1) * 0.5f) : ix + 0.5f;
                        float fy = subs == 4 ? (iy + 0.25f + (si & 2) * 0.25f) : iy + 0.5f;
                        int sx = (int)((fx - dx0) / scale);
                        int syi = (int)((fy - dy0) / scale);
                        if (sx >= 0 && sx < g->w && syi >= 0 && syi < g->h)
                        {
                            int idx = syi * g->w + sx;
                            uint8_t byte = g->bits[idx >> 1];
                            int nib = (idx & 1) ? (byte & 15) : (byte >> 4);
                            cov += (float)nib / 15.0f;
                        }
                    }
                    cov /= (float)subs;
                    if (cov > 0.003f) pd_fb_blend_pixel(fb, ix, iy, color, cov);
                }
            }
        }
        pen_x += (float)g->adv100 * 0.01f * scale;
    }
    }
}

void pd_fb_text_align(PdFB *fb, PdRect r, float size, uint32_t color, int align, const char *s)
{
    float tw = pd_text_width(s, size);
    float x = r.x;
    float baseline = r.y + r.h * 0.5f + size * 0.36f;
    if (align == 1) x = r.x + (r.w - tw) * 0.5f;
    else if (align == 2) x = r.x + r.w - tw;
    pd_fb_text(fb, x, baseline, size, color, s);
}
void pd_fb_text_wrap(PdFB *fb, float x, float y_top, float max_w, float line_h, float size, uint32_t color, const char *s)
{
    float y = y_top + size * 0.8f;
    const char *p = s ? s : "";
    while (*p)
    {
        char line[256];
        int n = 0;
        const char *q = p;
        float w = 0.0f;
        int last_space = -1;
        /* accumulate words until exceeding max_w */
        while (*q)
        {
            char tmp[4];
            const char *save = q;
            uint32_t cp = utf8_next(&q);
            if (cp == ' ') last_space = n;
            if (cp < 128) { tmp[0] = (char)cp; tmp[1] = 0; }
            else { char b[8]; int i; const unsigned char *u = (const unsigned char *)save; for (i = 0; i < 4 && u[i]; i++) b[i] = (char)u[i]; b[i] = 0; (void)b; tmp[0] = '?'; tmp[1] = 0; }
            w += pd_text_width(tmp, size);
            if (w > max_w && n > 0) break;
            if (n < (int)sizeof line - 1) line[n++] = (char)(cp < 128 ? cp : '?');
            if (cp == '\n') { q = save + 1; break; }
        }
        if (n == 0 && !*q) break;
        if (last_space > 0 && w > max_w)
        {
            /* rewind to last space */
            const char *r = p;
            int m = 0;
            while (r < q && *r != ' ') { if (m < (int)sizeof line - 1) line[m++] = *r; r++; }
            /* walk to just after the word that fits */
            {
                const char *qq = p;
                float ww = 0.0f;
                int ln = 0;
                last_space = -1;
                while (*qq)
                {
                    char t2[4];
                    const char *sv = qq;
                    uint32_t cp2 = utf8_next(&qq);
                    if (cp2 == ' ') last_space = ln;
                    t2[0] = (cp2 < 128 ? (char)cp2 : '?'); t2[1] = 0;
                    ww += pd_text_width(t2, size);
                    if (ww > max_w && ln > 0) break;
                    ln++;
                    (void)sv;
                }
                if (last_space > 0)
                {
                    /* cut line at last_space */
                    const char *rr = p;
                    int mm = 0, i2;
                    for (i2 = 0; i2 < last_space && *rr; i2++) { if (mm < (int)sizeof line - 1) line[mm++] = *rr; rr++; }
                    n = mm;
                    p = rr + 1; /* skip the space */
                }
                else { n = ln; p = qq; }
            }
            (void)m;
        }
        else
        {
            p = q;
            if (p > s && p[-1] == ' ') p--;
        }
        line[n] = 0;
        pd_fb_text(fb, x, y, size, color, line);
        y += line_h;
        if (n == 0) break;
    }
}

/* ---- widget helpers ---------------------------------------------------------- */

static int inside_logical(PdEditor *ed, float lx, float ly, float rx, float ry, float rw, float rh)
{
    return lx >= rx && lx < rx + rw && ly >= ry && ly < ry + rh;
}

static void draw_button(PdFB *fb, PdEditor *ed, PdRect r, const char *label, int enabled)
{
    float lx = pd_editor_to_logical_x(ed, ed->mouse_x);
    float ly = pd_editor_to_logical_y(ed, ed->mouse_y);
    int hot = enabled && inside_logical(ed, lx, ly, r.x, r.y, r.w, r.h);
    uint32_t fill = !enabled ? C_PANEL : (hot ? C_BTN_HOV : C_BTN);
    pd_fb_fill_round(fb, r, 5, fill);
    pd_fb_border_round(fb, r, 5, 1, C_EDGE);
    pd_fb_text_align(fb, r, 12.5f, enabled ? C_TEXT : C_FAINT, 1, label);
}

static void draw_button_hot(PdFB *fb, PdEditor *ed, PdRect r, const char *label)
{
    float lx = pd_editor_to_logical_x(ed, ed->mouse_x);
    float ly = pd_editor_to_logical_y(ed, ed->mouse_y);
    int hot = inside_logical(ed, lx, ly, r.x, r.y, r.w, r.h);
    pd_fb_fill_round(fb, r, 5, hot ? 0xFFF0A840 : C_ACCENT);
    pd_fb_text_align(fb, r, 12.5f, 0xFF1A1408, 1, label);
}

/* ---- knobs ------------------------------------------------------------------- */

/* Knob sweep: 135deg (down-left, min) clockwise through top to
   135+270=405deg (down-right, max), screen-clockwise degrees. */
#define KNOB_A0 135.0f
#define KNOB_SWEEP 270.0f

static void draw_knob(PdFB *fb, PdEditor *ed, float cx, float cy, float r, float t, int enabled)
{
    float lx = pd_editor_to_logical_x(ed, ed->mouse_x);
    float ly = pd_editor_to_logical_y(ed, ed->mouse_y);
    int hot = enabled && lx >= cx - r - 3.0f && lx < cx + r + 3.0f &&
              ly >= cy - r - 3.0f && ly < cy + r + 3.0f;
    float ang, ca, sa;
    int tick;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    /* tick marks around the sweep */
    for (tick = 0; tick <= 10; tick++)
    {
        float a = (KNOB_A0 + KNOB_SWEEP * (float)tick / 10.0f) * 0.0174532925f;
        float cs = cosf(a), sn = sinf(a);
        pd_fb_line(fb, cx + cs * (r + 2.5f), cy + sn * (r + 2.5f),
                   cx + cs * (r + 5.0f), cy + sn * (r + 5.0f), 1.0f,
                   tick * 5 == (int)(t * 10.0f + 0.5f) * 5 ? C_ACCENT : C_FAINT);
    }
    /* drop shadow */
    pd_fb_circle(fb, cx, cy + 2.5f, r, fb->raylib ? pd_rgba(0, 0, 0, 90) : 0xFF0B0C0F);
    /* body: vertical gradient for a turned-metal look */
    pd_fb_circle_gradient(fb, cx, cy, r,
                          enabled ? (hot ? 0xFF4A5468 : 0xFF3D4654) : 0xFF2A2F38,
                          enabled ? 0xFF20252E : 0xFF191C22);
    pd_fb_ring(fb, cx, cy, r, 1.5f, hot ? C_ACCENT : C_EDGE);
    /* value arc */
    if (t > 0.002f)
        pd_fb_sector(fb, cx, cy, r * 0.64f, r * 0.88f, KNOB_A0, KNOB_A0 + KNOB_SWEEP * t,
                     enabled ? (hot ? 0xFFF0A840 : C_ACCENT) : 0xFF7A5A33);
    /* center cap */
    pd_fb_circle(fb, cx, cy, r * 0.30f, enabled ? 0xFF39424F : 0xFF242932);
    pd_fb_ring(fb, cx, cy, r * 0.30f, 1.0f, 0xFF14171C);
    /* pointer */
    ang = (KNOB_A0 + KNOB_SWEEP * t) * 0.0174532925f;
    ca = cosf(ang); sa = sinf(ang);
    pd_fb_line(fb, cx, cy, cx + ca * r * 0.58f, cy + sa * r * 0.58f,
               r * 0.12f > 2.0f ? r * 0.12f : 2.0f, enabled ? 0xFFF2EFE6 : C_FAINT);
}

/* Derived-parameter readout tile (firmware-style square): small label
   over a green value, on a raised panel. */
static void draw_derived_tile(PdFB *fb, PdRect r, const char *label, const char *value)
{
    pd_fb_fill_round(fb, r, 6, C_PANEL2);
    pd_fb_border_round(fb, r, 6, 1, C_EDGE);
    pd_fb_text_align(fb, (PdRect){ r.x + 4, r.y + 1, r.w - 8, 14 }, 10.0f, C_DIM, 1, label);
    pd_fb_text_align(fb, (PdRect){ r.x + 4, r.y + 16, r.w - 8, 16 }, 12.0f, 0xFF7AC74F, 1, value);
}

/* Knob with label + value centered underneath (grid cell content).
   Cell height is ed_knob_cell_h(r); grid rows use ed_knob_grid_step(r). */
static void draw_knob_cell(PdFB *fb, PdEditor *ed, float cx, float top, float r,
                           const char *label, const char *value, float t, int enabled)
{
    draw_knob(fb, ed, cx, top + r, r, t, enabled);
    pd_fb_text_align(fb, (PdRect){ cx - 70, top + 2.0f * r + 2, 140, 13 }, 11.5f, C_DIM, 1, label);
    pd_fb_text_align(fb, (PdRect){ cx - 70, top + 2.0f * r + 16, 140, 13 }, 11.5f,
                     enabled ? C_TEXT : C_FAINT, 1, value);
}

static void draw_text_field(PdFB *fb, PdEditor *ed, PdRect r, const char *text, int focused, float size,
                            const char *placeholder)
{
    const char *show = (text && text[0]) ? text : (placeholder ? placeholder : "");
    pd_fb_fill_round(fb, r, 4, C_PANEL2);
    pd_fb_border_round(fb, r, 4, focused ? 1.5f : 1.0f, focused ? C_ACCENT : C_EDGE);
    {
        float tw = pd_text_width(show, size);
        const char *draw_from = show;
        uint32_t color = (text && text[0]) ? C_TEXT : C_FAINT;   /* placeholder is faint */
        while (tw > r.w - 10 && draw_from[0])
        {
            const char *before = draw_from;
            (void)utf8_next(&draw_from);
            if (draw_from == before) break;
            tw = pd_text_width(draw_from, size);
        }
        pd_fb_text(fb, r.x + 6, r.y + r.h * 0.5f + size * 0.36f, size, color, draw_from);
        if (focused && (ed->tick_count / 16) % 2 == 0)
        {
            float cx = (text && text[0]) ? r.x + 6 + pd_text_width(draw_from, size) + 1 : r.x + 7;
            if (cx < r.x + r.w - 4)
                pd_fb_fill(fb, (PdRect){ cx, r.y + 4, 1.5f, r.h - 8 }, C_ACCENT);
        }
    }
}

static float slider_t(float v, float mn, float mx, int log_scale)
{
    float t;
    if (mx <= mn) return 0.0f;
    if (log_scale) t = (float)((log((double)v) - log((double)mn)) / (log((double)mx) - log((double)mn)));
    else t = (v - mn) / (mx - mn);
    return t < 0 ? 0 : (t > 1 ? 1 : t);
}

/* ---- formatting --------------------------------------------------------------- */

static void fmt_f(char *out, int max, float v, int decimals)
{
    char fmt[8];
    snprintf(fmt, sizeof fmt, "%%.%df", decimals);
    snprintf(out, (size_t)max, fmt, (double)v);
}

static void fmt_field_value(PdEditor *ed, int field, char *out, int max)
{
    float v = pd_editor_field_get(ed, field);
    switch (field)
    {
    case DF_FREQ: fmt_f(out, max, v, 0); break;
    case DF_PAN: fmt_f(out, max, v, 2); break;
    case DF_GW: case DF_GH: case DF_GD: fmt_f(out, max, v, 1); break;
    case DF_WALL: fmt_f(out, max, v, 1); break;
    case DF_CYMDIAM: fmt_f(out, max, v, 1); break;
    case DF_CYMTHICK: fmt_f(out, max, v, 2); break;
    case DF_PERCSIZE: fmt_f(out, max, v, 1); break;
    default: fmt_f(out, max, v, 2); break;
    }
}

/* ---- dropdown geometry (shared with input) --------------------------------------- */

#define ED_DD_VISIBLE 16

void pd_editor_dd_geometry(PdEditor *ed, float *x, float *y, float *w, float *h, int *rows)
{
    /* defined in pd_editor.c's hit-test terms; duplicated here for draw */
    extern int pd_editor_dd_count(PdEditor *ed);
    int n = pd_editor_dd_count(ed);
    float bx = 0, by = 0, bw = 200;
    int visible = n < ED_DD_VISIBLE ? n : ED_DD_VISIBLE;
    switch (ed->dd_open)
    {
    case DD_PROGRAM: bx = ED_PROG_X; by = ED_PROG_Y + ED_PROG_H + 2; bw = ED_PROG_W; break;
    case DD_CATEGORY: bx = ED_CAT_X; by = ED_CAT_Y + ED_CAT_H + 2; bw = ED_CAT_W; break;
    case DD_COPYCAT: bx = ED_CP_X + 110; by = ED_CP_Y + 108; bw = 260; break;
    case DD_PADINST: bx = 230; by = ED_PADBAR_Y + ED_PADBAR_H + 2; bw = 296; break;
    case DD_KIND: bx = ED_DZ_X + 140; by = ED_DZ_Y + 100 + 32; bw = 440; break;
    case DD_MODAL_P1: case DD_CYM_P1: case DD_MEMB_P2:
    {
        /* dropdown rows come first in the Drum Designer (p1 row, then p2) */
        float fy = ED_DZ_Y + 146;
        const KindSpec *ks = pd_editor_kind_spec(ed->cur.kind);
        if (ed->dd_open == DD_MEMB_P2 && ks->p1mode == 2) fy += 34;
        bx = ED_DZ_X + 140; by = fy + 30; bw = 440;
        break;
    }
    case DD_SHAPE: case DD_MATERIAL: case DD_CYM_PROFILE: case DD_CYM_MATERIAL: case DD_PERC_MATERIAL:
        /* popup below its field row: title(32) then rows of 32px
           (+2 gap): first dropdown at +64+2, second at +96+2 */
        bx = ED_PD_X + 390; by = ED_PD_Y + 92 - (float)ed->phys_rscroll + (ed->dd_open == DD_MATERIAL || ed->dd_open == DD_CYM_MATERIAL ? 98 : 66); bw = 290;
        break;
    default: break;
    }
    /* keep the list on screen */
    if (by + (float)visible * 24.0f > (float)ED_H - 6) by = (float)ED_H - 6 - (float)visible * 24.0f;
    if (by < 6) by = 6;
    *x = bx; *y = by; *w = bw; *h = (float)visible * 24.0f; *rows = visible;
}

static void draw_dropdown_list(PdFB *fb, PdEditor *ed)
{
    extern int pd_editor_dd_count(PdEditor *ed);
    extern const char *pd_editor_dd_label(PdEditor *ed, int idx);
    extern int pd_editor_dd_is_heading(PdEditor *ed, int idx);
    int n = pd_editor_dd_count(ed);
    int i, visible;
    float x, y, w, h;
    int rows;
    PdRect r;
    if (n <= 0) return;
    pd_editor_dd_geometry(ed, &x, &y, &w, &h, &rows);
    visible = rows;
    if (ed->dd_scroll < 0) ed->dd_scroll = 0;
    if (ed->dd_scroll > n - visible) ed->dd_scroll = n - visible > 0 ? n - visible : 0;
    r.x = x; r.y = y; r.w = w; r.h = h;
    pd_fb_fill_round(fb, r, 6, C_PANEL2);
    pd_fb_border_round(fb, r, 6, 1.5f, C_ACCENT);
    for (i = 0; i < visible; i++)
    {
        int idx = ed->dd_scroll + i;
        float ry = y + i * 24.0f;
        float lx = pd_editor_to_logical_x(ed, ed->mouse_x);
        float ly = pd_editor_to_logical_y(ed, ed->mouse_y);
        int hot, heading;
        if (idx >= n) break;
        heading = pd_editor_dd_is_heading(ed, idx);
        hot = !heading && inside_logical(ed, lx, ly, x, ry, w - (n > visible ? 14.0f : 0.0f), 24.0f);
        if (heading)
        {
            pd_fb_fill(fb, (PdRect){ x + 2, ry + 1, w - 4, 22 }, C_PANEL);
            pd_fb_text(fb, x + 10, ry + 16.5f, 11.5f, C_ACCENT, pd_editor_dd_label(ed, idx));
        }
        else
        {
            if (hot) pd_fb_fill(fb, (PdRect){ x + 2, ry + 1, w - 4, 22 }, C_BTN_HOV);
            pd_fb_text(fb, x + 10, ry + 16.5f, 12.0f, hot ? C_TEXT : C_DIM, pd_editor_dd_label(ed, idx));
        }
    }
    /* scrollbar */
    if (n > visible)
    {
        float th = h * (float)visible / (float)n;
        float ty = y + (h - th) * (float)ed->dd_scroll / (float)(n - visible);
        pd_fb_fill_round(fb, (PdRect){ x + w - 10, y + 3, 5, h - 6 }, 2, C_TRACK);
        pd_fb_fill_round(fb, (PdRect){ x + w - 10, ty, 5, th > 24 ? th : 24 }, 2, C_FAINT);
    }
}

/* ---- main draw ------------------------------------------------------------------- */

void pd_editor_draw(PdEditor *ed, uint32_t *pixels, int fb_width, int fb_height)
{
    PdFB fb;
    int prog, i;

    if (!ed || !pixels || fb_width <= 0 || fb_height <= 0) return;
    fb.px = pixels; fb.w = fb_width; fb.h = fb_height;
    fb.sx = (float)fb_width / (float)ED_W;
    fb.sy = (float)fb_height / (float)ED_H;
    fb.raylib = pd_raylib_try_begin(fb_width, fb_height, fb.sx, fb.sy);
    g_rl_text = fb.raylib;
    g_rl_sx = fb.sx; g_rl_sy = fb.sy;

    pd_editor_sync_params(ed);
    prog = (int)ed->params[PD_PAR_PROGRAM];

    pd_fb_fill(&fb, (PdRect){ 0, 0, ED_W, ED_H }, C_BG);

    /* ---- header: title row ---- */
    pd_fb_text(&fb, 12, 24, 17.0f, C_ACCENT, "PHYSICAL DRUMMER");
    pd_fb_text(&fb, 12 + pd_text_width("PHYSICAL DRUMMER", 17.0f) + 10, 24, 11.0f, C_FAINT,
               "v" PD_EDITOR_VERSION);
    pd_fb_text(&fb, 288, 24, 12.0f, C_FAINT, "physical-modelling percussion · no samples");
    if (ed->status_ticks > 0 && ed->status[0])
    {
        PdRect sr = { 500, 4, 368, 20 };
        pd_fb_text_align(&fb, sr, 11.5f, C_DIM, 2, ed->status);
    }
    /* divider line below the title row */
    pd_fb_fill(&fb, (PdRect){ 12, ED_HDR_NAME_Y - 8, ED_W - 24, 1 }, C_EDGE);
    /* ---- Name row ---- */
    pd_fb_text(&fb, 12, ED_HDR_NAME_Y + 18, 12.5f, C_DIM, "Name");
    draw_text_field(&fb, ed, (PdRect){ ED_HDR_NAME_X, ED_HDR_NAME_Y, ED_HDR_NAME_W, ED_HDR_NAME_H },
                    ed->patch_name_buf, ed->focus == TF_PATCHNAME, 13.0f, NULL);
    if (pd_instance_is_dirty(ed->inst))
        pd_fb_text(&fb, ED_HDR_NAME_X + ED_HDR_NAME_W + 6, ED_HDR_NAME_Y + 18, 12.0f, C_ACCENT, "\xE2\x97\x8F");
    /* ---- Category row ---- */
    pd_fb_text(&fb, 12, ED_CAT_Y + 18, 12.5f, C_DIM, "Category");
    {
        PdRect r = { ED_CAT_X, ED_CAT_Y, ED_CAT_W, ED_CAT_H };
        pd_fb_fill_round(&fb, r, 5, C_PANEL2);
        pd_fb_border_round(&fb, r, 5, 1, C_EDGE);
        pd_fb_text_align(&fb, (PdRect){ r.x + 10, r.y, r.w - 34, r.h }, 12.5f, C_TEXT, 0, pd_patch_category_name(ed->patch.category));
        pd_fb_text(&fb, r.x + r.w - 22, r.y + 18, 12.0f, C_DIM, "\xE2\x96\xBC");
    }
    /* ---- Programme row (base factory kit; pads/keys follow it) ---- */
    pd_fb_text(&fb, 12, ED_PROG_Y + 18, 12.5f, C_DIM, "Programme");
    {
        PdRect r = { ED_PROG_X, ED_PROG_Y, ED_PROG_W, ED_PROG_H };
        pd_fb_fill_round(&fb, r, 5, C_PANEL2);
        pd_fb_border_round(&fb, r, 5, 1, C_EDGE);
        pd_fb_text_align(&fb, (PdRect){ r.x + 10, r.y, r.w - 34, r.h }, 12.5f, C_TEXT, 0, pd_engine_program_name(prog));
        pd_fb_text(&fb, r.x + r.w - 22, r.y + 18, 12.0f, C_DIM, "\xE2\x96\xBC");
    }
    draw_button(&fb, ed, (PdRect){ ED_BTN_COPY_X, ED_BTN_Y, ED_BTN_COPY_W, ED_BTN_H }, "Copy preset", 1);
    draw_button(&fb, ed, (PdRect){ ED_BTN_IMPORT_X, ED_BTN_IO_Y, ED_BTN_IMPORT_W, ED_BTN_H }, "Import .pd", 1);
    draw_button(&fb, ed, (PdRect){ ED_BTN_EXPORT_X, ED_BTN_IO_Y, ED_BTN_EXPORT_W, ED_BTN_H }, "Export .pd", 1);
    draw_button(&fb, ed, (PdRect){ ED_BTN_FW_X, ED_BTN_IO_Y, ED_BTN_FW_W, ED_BTN_H }, "Export FW", 1);
    /* divider line below the Export FW button row */
    pd_fb_fill(&fb, (PdRect){ 12, ED_BTN_Y + ED_BTN_H + 6, ED_W - 24, 1 }, C_EDGE);

    /* ---- tabs ---- */
    {
        static const char *const tabs[TAB_COUNT] = { "Presets", "Pads", "GM", "Effects" };
        int ti;
        for (ti = 0; ti < TAB_COUNT; ti++)
        {
            float tx = 12 + ti * (ED_TAB_W + 8);
            PdRect r = { tx, ED_TAB_Y, ED_TAB_W, ED_TAB_H };
            int on = ed->tab == ti;
            int enabled = !(ti == TAB_GM && !pd_engine_is_pad_program(prog));
            pd_fb_fill_round(&fb, r, 6, on ? C_ACCENT : C_BTN);
            pd_fb_border_round(&fb, r, 6, 1, on ? C_ACCENT : C_EDGE);
            pd_fb_text_align(&fb, r, 13.0f, on ? 0xFF1A1408 : (enabled ? C_TEXT : C_FAINT), 1, tabs[ti]);
        }
    }

    if (ed->tab == TAB_PRESETS)
    {
        static const int ids[3][8] = { {0,1,2,-1,-1,-1,-1,-1}, {3,4,5,6,7,16,-1,-1}, {8,9,10,11,12,13,14,15} };
        static const char *const gname[3] = { "DRUM KITS", "PERCUSSION", "TUNED" };
        float gy = ED_PRE_Y;
        int g;
        for (g = 0; g < 3; g++)
        {
            float bx = 12;
            float by = gy + 22;
            pd_fb_text(&fb, 12, gy + 14, 11.5f, C_DIM, gname[g]);
            for (i = 0; i < 8; i++)
            {
                int id = ids[g][i];
                float bw;
                PdRect r;
                if (id < 0) break;
                bw = 60 + (float)strlen(pd_engine_program_name(id)) * 7.0f;
                if (bx + bw > 868) { bx = 12; by += 38; }
                r.x = bx; r.y = by; r.w = bw; r.h = ED_PRE_BTN_H;
                pd_fb_fill_round(&fb, r, 6, id == prog ? C_ACCENT : C_BTN);
                pd_fb_border_round(&fb, r, 6, 1, id == prog ? C_ACCENT : C_EDGE);
                pd_fb_text_align(&fb, r, 12.5f, id == prog ? 0xFF1A1408 : C_TEXT, 1, pd_engine_program_name(id));
                bx += bw + 8;
            }
            /* imported user presets (blue); x removes, name applies */
            for (i = 0; i < ed->user_count; i++)
            {
                float bw;
                PdRect r;
                int on;
                if (ed->user_presets[i].category != g) continue;
                bw = 60 + (float)strlen(ed->user_presets[i].name) * 7.0f + 24.0f;
                if (bx + bw > 868) { bx = 12; by += 38; }
                r.x = bx; r.y = by; r.w = bw; r.h = ED_PRE_BTN_H;
                on = (i == ed->user_active);
                pd_fb_fill_round(&fb, r, 6, on ? C_USER_HOV : C_USER);
                pd_fb_border_round(&fb, r, 6, 1, on ? 0xFF8FB4FF : 0xFF1E4FA0);
                pd_fb_text_align(&fb, (PdRect){ r.x + 4, r.y, r.w - 28, r.h }, 12.5f, 0xFFFFFFFF, 1, ed->user_presets[i].name);
                pd_fb_text_align(&fb, (PdRect){ r.x + r.w - 24, r.y, 24, r.h }, 12.5f, 0xFFD6E4FF, 1, "x");
                bx += bw + 8;
            }
            gy = by + 38;
        }
        /* patch library note */
        pd_fb_text(&fb, 12, ED_LIB_Y + 14, 12.0f, C_DIM, "PATCH LIBRARY");
        pd_fb_text_wrap(&fb, 12, ED_LIB_Y + 24, 850, 17, 12.0f, C_FAINT,
            "Imported .pd patches appear here as blue presets under their category - click one to load its pads, x (or Delete while active) to remove it. Edit Name/Category in the header; edits are kept when you switch away and back. Export .pd writes JSON; Export FW writes the device binary patch.");
    }
    else if (ed->tab == TAB_PADS)
    {
        if (pd_engine_is_pad_program(prog))
        {
            char sub[128];
            /* toolbar */
            draw_button_hot(&fb, ed, (PdRect){ 12, ED_PADBAR_Y, 96, ED_PADBAR_H }, "EDIT PAD");
            draw_button(&fb, ed, (PdRect){ 114, ED_PADBAR_Y, 110, ED_PADBAR_H }, "DESIGNER", 1);
            /* instrument dropdown */
            {
                PdRect r = { 230, ED_PADBAR_Y, 296, ED_PADBAR_H };
                int idx = ed->pending_inst >= 0 ? ed->pending_inst
                                                : pd_editor_pad_inst(ed, ed->sel_pad);
                const char *txt = idx >= 0 ? "" : "Available instruments";
                char buf[80];
                if (idx >= 0)
                {
                    extern const char *pd_editor_inst_label(int idx2);
                    snprintf(buf, sizeof buf, "%s", pd_editor_inst_label(idx));
                    txt = buf;
                }
                pd_fb_fill_round(&fb, r, 5, C_PANEL2);
                pd_fb_border_round(&fb, r, 5, 1, C_EDGE);
                pd_fb_text_align(&fb, (PdRect){ r.x + 10, r.y, r.w - 34, r.h }, 12.0f, C_TEXT, 0, txt);
                pd_fb_text(&fb, r.x + r.w - 22, r.y + 19, 12.0f, C_DIM, "\xE2\x96\xBC");
            }
            draw_button(&fb, ed, (PdRect){ 532, ED_PADBAR_Y, 150, ED_PADBAR_H }, "SET PAD", 1);
            {
                /* label right of SET PAD; shrink the pad name to fit the rest of the row */
                char nm[48];
                const char *full = pd_editor_pad_display_name(ed, ed->sel_pad);
                float size = 12.0f;
                int n2 = 0;
                while (full[n2] && n2 < (int)sizeof nm - 4) { nm[n2] = full[n2]; n2++; }
                nm[n2] = 0;
                while (n2 > 3 && pd_text_width(nm, size) > 176.0f)
                {
                    nm[--n2] = 0;
                    memcpy(nm + n2, "...", 4);
                }
                (void)size;
                snprintf(sub, sizeof sub, "PAD %d · %s", ed->sel_pad + 1, nm);
            }
            pd_fb_text(&fb, 694, ED_PADBAR_Y + 19, 12.0f, C_DIM, sub);

            /* pad grid: pad 1 bottom-left (device layout), rows top->bottom 13-16, 9-12, 5-8, 1-4 */
            for (i = 0; i < 16; i++)
            {
                int col = i % 4, row = (15 - i) / 4;
                float x = ED_PAD_X0 + col * (ED_PAD_W + ED_PAD_GAP);
                float y = ED_PAD_Y0 + row * (ED_PAD_H + ED_PAD_GAP);
                PdRect r = { x, y, ED_PAD_W, ED_PAD_H };
                int sel = i == ed->sel_pad;
                int edited = pd_editor_pad_is_edited(ed, i);
                const char *label = pd_editor_pad_display_name(ed, i);
                char note[32];
                /* 3D pad: drop shadow, vertical-gradient body, bevel
                   highlights, then the selection/edited border. */
                {
                    uint32_t body_top = sel ? 0xFF58503E : 0xFF363D47;
                    uint32_t body_bot = sel ? 0xFF3A3527 : 0xFF22262E;
                    if (ed->flash[i] > 0)
                    {
                        float t = (float)ed->flash[i] / 12.0f * 0.55f;
                        body_top = lerp_color(body_top, 0xFFFFFFFFu, t);
                        body_bot = lerp_color(body_bot, 0xFFE8E4D8u, t);
                    }
                    pd_fb_fill_round(&fb, (PdRect){ x + 3, y + 4, r.w, r.h }, 8,
                                     fb.raylib ? pd_rgba(0, 0, 0, 110) : 0xFF0B0C0F);
                    pd_fb_fill_round_gradient(&fb, r, 8, body_top, body_bot);
                    pd_fb_fill(&fb, (PdRect){ x + 8, y + 2, r.w - 16, 1 },
                               fb.raylib ? pd_rgba(255, 255, 255, ed->flash[i] > 0 ? 70 : 46)
                                         : (ed->flash[i] > 0 ? 0xFF6A7076 : 0xFF4A515C));
                    pd_fb_fill(&fb, (PdRect){ x + 8, y + r.h - 3, r.w - 16, 1 },
                               fb.raylib ? pd_rgba(0, 0, 0, 90) : 0xFF14161A);
                    pd_fb_border_round(&fb, r, 8, sel ? 2.0f : 1.0f,
                                       sel ? C_ACCENT : (edited ? 0xFF5A7A3A : C_EDGE));
                }
                {
                    float size = 14.0f;
                    char tmp[64];
                    int n = 0;
                    while (label[n] && n < (int)sizeof tmp - 4) { tmp[n] = label[n]; n++; }
                    tmp[n] = 0;
                    while (size > 10.0f && pd_text_width(tmp, size) > r.w - 16) size -= 0.5f;
                    while (n > 3 && pd_text_width(tmp, size) > r.w - 16)
                    {
                        tmp[--n] = 0;
                        memcpy(tmp + n, "...", 4);
                    }
                    pd_fb_text_align(&fb, (PdRect){ x + 6, y + 8, r.w - 12, 20 }, size, sel ? C_TEXT : C_DIM, 1, tmp);
                }
                {
                    const unsigned char *cell = pd_pad_sprite_cell(ed, prog, i);
                    if (cell)
                    {
                        float iw = 56.0f, ih = 56.0f;
                        float ix0 = x + (r.w - iw) * 0.5f;
                        float iy0 = y + 28.0f;
                        if (iy0 + ih > y + r.h - 20.0f) { ih = (y + r.h - 20.0f) - iy0; iw = ih; ix0 = x + (r.w - iw) * 0.5f; }
                        pd_fb_image(&fb, ix0, iy0, iw, ih, cell);
                    }
                }
                snprintf(note, sizeof note, "NOTE %d · %c", 84 + i, "1234QWERASDFZXCV"[i]);
                pd_fb_text_align(&fb, (PdRect){ x + 6, y + r.h - 22, r.w - 12, 16 }, 10.5f, C_FAINT, 1, note);
            }
        }
        else
        {
            int root = pd_engine_root_note(prog);
            float kx0 = 12, ky0 = 212, kw = 856, kh = 140;
            float white_w;
            int k, wi = 0, whites = 0;
            static const int blackset[12] = { 0,1,0,1,0,0,1,0,1,0,1,0 };
            for (k = 0; k <= 24; k++) if (!blackset[k % 12]) whites++;
            white_w = kw / (float)(whites > 0 ? whites : 1);
            pd_fb_text(&fb, 12, 188, 12.0f, C_DIM, "KEYBOARD - click and hold to play (keys A W S E D F T G Y H U J)");
            for (k = 0; k <= 24; k++)
            {
                int is_black = blackset[k % 12];
                if (!is_black)
                {
                    float bx = kx0 + wi * white_w;
                    PdRect r = { bx + 1, ky0, white_w - 2, kh };
                    pd_fb_fill_round_gradient(&fb, r, 4, 0xFFFFFFFF, 0xFFC9C4B8);
                    if (k % 12 == 0)
                        pd_fb_text(&fb, bx + 6, ky0 + kh - 12, 11.0f, C_FAINT, "C");
                    wi++;
                }
            }
            wi = 0;
            for (k = 0; k <= 24; k++)
            {
                int is_black = blackset[k % 12];
                if (!is_black) { wi++; continue; }
                {
                    float bx = kx0 + wi * white_w - white_w * 0.32f;
                    PdRect r = { bx, ky0, white_w * 0.64f, kh * 0.62f };
                    pd_fb_fill_round_gradient(&fb, r, 4, 0xFF2E333B, 0xFF0E1013);
                    pd_fb_border_round(&fb, r, 4, 1, C_EDGE);
                }
            }
            (void)root;
        }
    }
    else if (ed->tab == TAB_GM)
    {
        int prog2 = prog;
        if (pd_engine_is_pad_program(prog2))
        {
            float gy0 = ED_TAB_Y + ED_TAB_H + 10;   /* 182 */
            float ly0 = gy0 + 26;                   /* 208: first pad row */
            int note;
            pd_fb_text(&fb, 12, gy0 + 14, 12.0f, C_DIM, "INCOMING MIDI NOTES 35-81 PLAY THESE - CLICK TO AUDITION");
            for (note = 35; note <= 81; note++)
            {
                int idx = note - 35;
                int col = idx % ED_GM_COLS;
                int row = idx / ED_GM_COLS - ed->gm_scroll;
                float x, y;
                PdRect r;
                char numbuf[32];
                int edited = 0, j;
                if (row < 0 || row > 3) continue;
                x = ED_GM_X + col * (ED_GM_CELL_W + ED_GM_CELL_GAP);
                y = ly0 + row * ED_GM_ROW_STEP;
                r.x = x; r.y = y; r.w = ED_GM_CELL_W; r.h = ED_GM_CELL_H;
                for (j = 0; j < 16; j++)
                {
                    /* GM link: a designed pad whose GM notes include this note */
                    if (ed->patch.slots[j].kind)
                    {
                        /* simplified: any designed pad is shown green when it matches a GM instrument */
                        PDDesignSlot gm;
                        memset(&gm, 0, sizeof gm);
                        if (pd_engine_gm_instrument(note, &gm) &&
                            gm.kind == ed->patch.slots[j].kind &&
                            gm.freq == ed->patch.slots[j].freq && gm.p1 == ed->patch.slots[j].p1 &&
                            gm.p2 == ed->patch.slots[j].p2 && gm.pan == ed->patch.slots[j].pan)
                            edited = 1;
                    }
                }
                /* pad-style cell: 3D body, name, image, note line */
                {
                    uint32_t body_top = 0xFF363D47, body_bot = 0xFF22262E;
                    pd_fb_fill_round(&fb, (PdRect){ x + 3, y + 4, r.w, r.h }, 8,
                                     fb.raylib ? pd_rgba(0, 0, 0, 110) : 0xFF0B0C0F);
                    pd_fb_fill_round_gradient(&fb, r, 8, body_top, body_bot);
                    pd_fb_fill(&fb, (PdRect){ x + 8, y + 2, r.w - 16, 1 },
                               fb.raylib ? pd_rgba(255, 255, 255, 46) : 0xFF4A515C);
                    pd_fb_fill(&fb, (PdRect){ x + 8, y + r.h - 3, r.w - 16, 1 },
                               fb.raylib ? pd_rgba(0, 0, 0, 90) : 0xFF14161A);
                    pd_fb_border_round(&fb, r, 8, edited ? 1.5f : 1.0f, edited ? 0xFF7AC74F : C_EDGE);
                }
                snprintf(numbuf, sizeof numbuf, "%s", pd_engine_gm_name(note));
                pd_fb_text_align(&fb, (PdRect){ x + 6, y + 8, r.w - 12, 20 }, 13.0f,
                                 edited ? 0xFF7AC74F : C_TEXT, 1, numbuf);
                {
                    const unsigned char *gcell = pd_gm_sprite_cell(pd_editor_gm_sprite_index(prog2, note));
                    if (gcell)
                    {
                        float gs = 72.0f;
                        float gx0 = x + (r.w - gs) * 0.5f;
                        float gy2 = y + 24.0f;
                        if (gy2 + gs > y + r.h - 18.0f) { gs = (y + r.h - 18.0f) - gy2; gx0 = x + (r.w - gs) * 0.5f; }
                        if (gs > 8.0f) pd_fb_image(&fb, gx0, gy2, gs, gs, gcell);
                    }
                }
                snprintf(numbuf, sizeof numbuf, "NOTE %d", note);
                pd_fb_text_align(&fb, (PdRect){ x + 6, y + r.h - 22, r.w - 12, 16 }, 10.5f,
                                 edited ? 0xFF7AC74F : C_FAINT, 1, numbuf);
            }
            pd_fb_text(&fb, 12, ED_GM_Y + ED_GM_H + 22, 11.5f, C_FAINT,
                       "A green outline means you have designed the pad that plays this note.");
            /* paging controls (also wheel-scrollable) */
            {
                float py = ED_GM_Y + ED_GM_H + 10;
                int page = ed->gm_scroll / ED_GM_PAGE_ROWS;
                char pbuf[32];
                draw_button(&fb, ed, (PdRect){ 430, py, 90, 26 }, "< Prev", ed->gm_scroll > 0);
                draw_button(&fb, ed, (PdRect){ 620, py, 90, 26 }, "Next >", ed->gm_scroll < 8);
                snprintf(pbuf, sizeof pbuf, "Page %d / %d", page + 1, ED_GM_PAGES);
                pd_fb_text_align(&fb, (PdRect){ 520, py, 100, 26 }, 12.0f, C_DIM, 1, pbuf);
            }
        }
    }
    else if (ed->tab == TAB_EFFECTS)
    {
        static const char *const card_names[5] = { "VOICE", "BODY", "SPACE", "KEYS & OUTPUT", "OUTPUT" };
        static const char *const card_hints[5] = {
            "timbre · ring length · strike response",
            "shell resonance · humanize · fine tune",
            "reverb · room size · stereo width",
            "octave for keyboard programs",
            "master level"
        };
        static const int cards[5][3] =
        {
            { PD_PAR_BRIGHTNESS, PD_PAR_DECAY, PD_PAR_HARDNESS },
            { PD_PAR_METALLIC, PD_PAR_BODY, PD_PAR_BODY_Q },
            { PD_PAR_HUMANIZE, PD_PAR_TUNE, PD_PAR_REVERB },
            { PD_PAR_SPACE, PD_PAR_WIDTH, PD_PAR_TRANSPOSE },
            { PD_PAR_OCTAVE, PD_PAR_MASTER, -1 }
        };
        static const int card_par[5][3] =
        {
            { PD_PAR_BRIGHTNESS, PD_PAR_DECAY, PD_PAR_HARDNESS },
            { PD_PAR_METALLIC, PD_PAR_BODY, PD_PAR_BODY_Q },
            { PD_PAR_HUMANIZE, PD_PAR_TUNE, PD_PAR_REVERB },
            { PD_PAR_SPACE, PD_PAR_WIDTH, PD_PAR_TRANSPOSE },
            { PD_PAR_OCTAVE, PD_PAR_MASTER, -1 }
        };
        int c, s;
        (void)cards;
        for (c = 0; c < 5; c++)
        {
            float cx = ED_FX_X + (c % 2) * (ED_FX_CARD_W + 24);
            float cy = ED_FX_Y + (c / 2) * (ED_FX_CARD_H + 10);
            PdRect r;
            if (c == 4) { cx = ED_FX_X; cy = ED_FX_Y + 2 * (ED_FX_CARD_H + 10); }
            r.x = cx; r.y = cy; r.w = ED_FX_CARD_W; r.h = ED_FX_CARD_H;
            pd_fb_fill_round(&fb, r, 8, C_PANEL);
            pd_fb_border_round(&fb, r, 8, 1, C_EDGE);
            /* accent bar */
            pd_fb_fill(&fb, (PdRect){ cx, cy + 8, 4, ED_FX_CARD_H - 16 }, C_ACCENT);
            pd_fb_text(&fb, cx + 14, cy + 22, 13.0f, C_TEXT, card_names[c]);
            pd_fb_text(&fb, cx + 14, cy + 36, 10.5f, C_FAINT, card_hints[c]);
            for (s = 0; s < 3; s++)
            {
                int id = card_par[c][s];
                float ccx = cx + ED_FX_KNOB_CX0 + (float)s * ED_FX_KNOB_CELL_W;
                float ctop = cy + ED_FX_KNOB_TOP;
                const PdParamDef *d;
                if (id < 0) break;
                d = pd_editor_param(id);
                if (!d) continue;
                if (id == PD_PAR_OCTAVE)
                {
                    /* stepper buttons in the first knob cell */
                    char ob[8];
                    float by = ctop + ED_FX_KNOB_R - 12.0f;
                    snprintf(ob, sizeof ob, "%+d", (int)ed->params[PD_PAR_OCTAVE]);
                    pd_fb_fill_round(&fb, (PdRect){ ccx - 32, by, 30, 24 }, 5, C_PANEL2);
                    pd_fb_border_round(&fb, (PdRect){ ccx - 32, by, 30, 24 }, 5, 1, C_EDGE);
                    pd_fb_text_align(&fb, (PdRect){ ccx - 32, by, 30, 24 }, 12.0f, C_DIM, 1, "\xE2\x97\x80");
                    pd_fb_fill_round(&fb, (PdRect){ ccx + 2, by, 30, 24 }, 5, C_PANEL2);
                    pd_fb_border_round(&fb, (PdRect){ ccx + 2, by, 30, 24 }, 5, 1, C_EDGE);
                    pd_fb_text_align(&fb, (PdRect){ ccx + 2, by, 30, 24 }, 12.0f, C_DIM, 1, "\xE2\x96\xB6");
                    pd_fb_text_align(&fb, (PdRect){ ccx - 70, ctop + 2.0f * ED_FX_KNOB_R + 2, 140, 13 }, 11.5f, C_DIM, 1, "Octave");
                    pd_fb_text_align(&fb, (PdRect){ ccx - 70, ctop + 2.0f * ED_FX_KNOB_R + 16, 140, 13 }, 11.5f, C_TEXT, 1, ob);
                    continue;
                }
                {
                    float v = ed->params[id];
                    char vbuf[32];
                    if (id == PD_PAR_TUNE || id == PD_PAR_TRANSPOSE)
                        snprintf(vbuf, sizeof vbuf, "%+.1f", (double)v);
                    else
                        fmt_f(vbuf, (int)sizeof vbuf, v, 2);
                    draw_knob_cell(&fb, ed, ccx, ctop, ED_FX_KNOB_R, d->name, vbuf,
                                   slider_t(v, d->min, d->max, 0), 1);
                }
            }
        }
    }

    /* (pad title lives in the Drum Designer dialog) */

    /* (status line lives in the header title row) */

    /* ---- Drum Designer dialog ---- */
    if (ed->dialog == DLG_DRUM)
    {
        float dx = ED_DZ_X, dy = ED_DZ_Y;
        const KindSpec *ks = pd_editor_kind_spec(ed->cur.kind);
        float fy;
        char sub[160];
        pd_fb_fill(&fb, (PdRect){ 0, 0, ED_W, ED_H }, pd_rgba(0, 0, 0, 150));
        pd_fb_fill_round(&fb, (PdRect){ dx, dy, ED_DZ_W, ED_DZ_H }, 10, C_PANEL);
        pd_fb_border_round(&fb, (PdRect){ dx, dy, ED_DZ_W, ED_DZ_H }, 10, 2, C_ACCENT);
        pd_fb_fill(&fb, (PdRect){ dx, dy + 8, 4, ED_DZ_H - 16 }, C_ACCENT);
        pd_fb_text(&fb, dx + 16, dy + 28, 16.0f, C_ACCENT, "DRUM DESIGNER");
        snprintf(sub, sizeof sub, "%s · pad %d · note %d · factory: %s%s",
                 ed->patch.name, ed->sel_pad + 1, 84 + ed->sel_pad,
                 pd_engine_factory_pad_name(prog, ed->sel_pad),
                 ed->cur_designed ? " · edited" : "");
        pd_fb_text(&fb, dx + 16, dy + 44, 11.5f, C_DIM, sub);
        draw_button(&fb, ed, (PdRect){ dx + ED_DZ_W - 44, dy + 8, 36, 28 }, "X", 1);
        /* pad title (firmware Drum Designer shows the pad's name here too) */
        pd_fb_text(&fb, dx + 16, dy + 68, 12.0f, C_DIM, "PAD TITLE");
        draw_text_field(&fb, ed, (PdRect){ dx + 140, dy + 50, 440, 28 }, ed->pad_title_buf, ed->focus == TF_PADTITLE, 12.0f,
                        pd_editor_pad_display_name(ed, ed->sel_pad));
        pd_fb_text(&fb, dx + 16, dy + 94, 10.5f, C_FAINT, "blank = derived name");
        /* kind dropdown */
        pd_fb_text(&fb, dx + 16, dy + 118, 12.0f, C_DIM, "INSTRUMENT");
        {
            PdRect r = { dx + 140, dy + 100, 440, 30 };
            pd_fb_fill_round(&fb, r, 5, C_PANEL2);
            pd_fb_border_round(&fb, r, 5, 1, C_EDGE);
            pd_fb_text_align(&fb, (PdRect){ r.x + 10, r.y, r.w - 34, r.h }, 12.5f, C_TEXT, 0,
                             ed->cur.kind == 0 ? "Factory sound" : ks->name);
            pd_fb_text(&fb, r.x + r.w - 22, r.y + 20, 12.0f, C_DIM, "\xE2\x96\xBC");
        }
        fy = dy + 146;
        /* dropdown rows first (full width), then the knob grid below */
        if (ks->p1mode == 2)
        {
            const char *nm = "";
            const PdParamDef *unused = NULL;
            (void)unused;
            if (ed->cur.kind == 6) nm = pd_engine_cym_profile_name((int)(ed->cur.p1 + 0.5f));
            else if (ed->cur.kind == 9) nm = pd_engine_modal_preset_name((int)(ed->cur.p1 + 0.5f));
            pd_fb_text(&fb, dx + 142, fy + 18, 12.0f, C_DIM, ks->p1_label);
            {
                PdRect r = { dx + 140, fy, 440, 28 };
                pd_fb_fill_round(&fb, r, 5, C_PANEL2);
                pd_fb_border_round(&fb, r, 5, 1, C_EDGE);
                pd_fb_text_align(&fb, (PdRect){ r.x + 10, r.y, r.w - 34, r.h }, 12.5f, C_TEXT, 0, nm);
                pd_fb_text(&fb, r.x + r.w - 22, r.y + 19, 12.0f, C_DIM, "\xE2\x96\xBC");
            }
            fy += 34;
        }
        if (ks->p2mode == 2)
        {
            const char *nm = "";
            if (ed->cur.kind == 12)
            {
                static const char *const memb[12] = {
                    "Conga open","Conga slap","Conga mute","Bongo","Tom","Cajon bass",
                    "Cajon slap","Cajon tap","Timbale","Timbale rim","Timpani","Frame drum" };
                int vi = (int)(ed->cur.p2 + 0.5f);
                nm = (vi >= 0 && vi < 12) ? memb[vi] : "";
            }
            else if (ed->cur.kind == 15) nm = ed->cur.p2 > 0.5f ? "Open" : "Muted";
            pd_fb_text(&fb, dx + 142, fy + 18, 12.0f, C_DIM, ks->p2_label);
            {
                PdRect r = { dx + 140, fy, 440, 28 };
                pd_fb_fill_round(&fb, r, 5, C_PANEL2);
                pd_fb_border_round(&fb, r, 5, 1, C_EDGE);
                pd_fb_text_align(&fb, (PdRect){ r.x + 10, r.y, r.w - 34, r.h }, 12.5f, C_TEXT, 0, nm);
                pd_fb_text(&fb, r.x + r.w - 22, r.y + 19, 12.0f, C_DIM, "\xE2\x96\xBC");
            }
            fy += 34;
        }
        {
            /* knob grid: freq, p1/p2 sliders (mode 1), pan/level/ensemble */
            float grid_top = fy + 12;
            int ki = 0;
            float kcx, ktop;
            if (ks->freq_label[0])
            {
                float mn, mx, v;
                char vb[24];
                pd_editor_field_range(ed, DF_FREQ, &mn, &mx);
                v = ed->cur.freq;
                fmt_f(vb, (int)sizeof vb, v, 0);
                ed_knob_grid_pos(dx + 16, grid_top, ED_DZ_KNOB_COLS, ED_DZ_KNOB_CELL_W, ED_DZ_KNOB_R, ki++, &kcx, &ktop);
                draw_knob_cell(&fb, ed, kcx, ktop, ED_DZ_KNOB_R, ks->freq_label, vb, slider_t(v, mn, mx, 1), 1);
            }
            if (ks->p1mode == 1)
            {
                float mn, mx, v;
                char vb[24];
                pd_editor_field_range(ed, DF_P1, &mn, &mx);
                v = ed->cur.p1;
                fmt_f(vb, (int)sizeof vb, v, 2);
                ed_knob_grid_pos(dx + 16, grid_top, ED_DZ_KNOB_COLS, ED_DZ_KNOB_CELL_W, ED_DZ_KNOB_R, ki++, &kcx, &ktop);
                draw_knob_cell(&fb, ed, kcx, ktop, ED_DZ_KNOB_R, ks->p1_label, vb, slider_t(v, mn, mx, 0), 1);
            }
            if (ks->p2mode == 1)
            {
                float mn, mx, v;
                char vb[24];
                pd_editor_field_range(ed, DF_P2, &mn, &mx);
                v = ed->cur.p2;
                fmt_f(vb, (int)sizeof vb, v, 2);
                ed_knob_grid_pos(dx + 16, grid_top, ED_DZ_KNOB_COLS, ED_DZ_KNOB_CELL_W, ED_DZ_KNOB_R, ki++, &kcx, &ktop);
                draw_knob_cell(&fb, ed, kcx, ktop, ED_DZ_KNOB_R, ks->p2_label, vb, slider_t(v, mn, mx, 0), 1);
            }
            {
                static const int af[3] = { DF_PAN, DF_LEVEL, DF_ENS };
                static const char *const alabel[3] = { "Pan", "Level", "Ensemble" };
                int ai;
                for (ai = 0; ai < 3; ai++)
                {
                    float mn, mx, v;
                    char vb[24];
                    pd_editor_field_range(ed, af[ai], &mn, &mx);
                    v = pd_editor_field_get(ed, af[ai]);
                    fmt_field_value(ed, af[ai], vb, (int)sizeof vb);
                    ed_knob_grid_pos(dx + 16, grid_top, ED_DZ_KNOB_COLS, ED_DZ_KNOB_CELL_W, ED_DZ_KNOB_R, ki++, &kcx, &ktop);
                    draw_knob_cell(&fb, ed, kcx, ktop, ED_DZ_KNOB_R, alabel[ai], vb, slider_t(v, mn, mx, 0), 1);
                }
            }
            fy = grid_top + (float)((ki + ED_DZ_KNOB_COLS - 1) / ED_DZ_KNOB_COLS) * ed_knob_grid_step(ED_DZ_KNOB_R);
        }
        if (ed->cur.kind == 16)
        {
            float mn, mx, v;
            char vb[24];
            static const int gf[8] = { DF_GW, DF_GH, DF_GD, DF_WALL, DF_TENSION, DF_DAMP, DF_STRIKE, DF_WIRES };
            int gi;
            pd_fb_text(&fb, dx + 16, fy + 12, 11.5f, C_DIM, "GEOMETRY");
            fy += 30;
            for (gi = 0; gi < 8; gi++)
            {
                float kcx, ktop;
                pd_editor_field_range(ed, gf[gi], &mn, &mx);
                v = pd_editor_field_get(ed, gf[gi]);
                fmt_field_value(ed, gf[gi], vb, (int)sizeof vb);
                ed_knob_grid_pos(dx + 16, fy, ED_DZ_KNOB_COLS, ED_DZ_KNOB_CELL_W, ED_DZ_KNOB_R, gi, &kcx, &ktop);
                draw_knob_cell(&fb, ed, kcx, ktop, ED_DZ_KNOB_R, pd_editor_field_label(gf[gi]), vb, slider_t(v, mn, mx, 0), 1);
            }
            fy += 2.0f * ed_knob_grid_step(ED_DZ_KNOB_R);
        }
        fy += 16;
        draw_button_hot(&fb, ed, (PdRect){ dx + 16, fy, 110, 32 }, "AUDITION");
        draw_button(&fb, ed, (PdRect){ dx + 132, fy, 140, 32 }, "ORIGINAL SOUND", 1);
        draw_button(&fb, ed, (PdRect){ dx + 278, fy, 120, 32 }, "RESET ALL PADS", 1);
        draw_button(&fb, ed, (PdRect){ dx + 404, fy, 180, 32 }, "CLOSE", 1);
        pd_fb_text_wrap(&fb, dx + 16, fy + 44, ED_DZ_W - 32, 16, 11.5f, C_FAINT,
            "Your changes replace the factory sound straight away: on the device pads, on the layout notes (84-99) and on the General MIDI notes this instrument stands for.");
    }

    /* ---- Physical Designer dialog ---- */
    if (ed->dialog == DLG_PHYS)
    {
        float dx = ED_PD_X, dy = ED_PD_Y;
        int fam = ed->phys_family;
        char sub[160];
        float top, bot;
        pd_fb_fill(&fb, (PdRect){ 0, 0, ED_W, ED_H }, pd_rgba(0, 0, 0, 150));
        pd_fb_fill_round(&fb, (PdRect){ dx, dy, ED_PD_W, ED_PD_H }, 10, C_PANEL);
        pd_fb_border_round(&fb, (PdRect){ dx, dy, ED_PD_W, ED_PD_H }, 10, 2, 0xFF7AC74F);
        pd_fb_fill(&fb, (PdRect){ dx, dy + 8, 4, ED_PD_H - 16 }, 0xFF7AC74F);
        pd_fb_text(&fb, dx + 16, dy + 28, 16.0f, 0xFF7AC74F, "PHYSICAL DESIGNER");
        snprintf(sub, sizeof sub, "%s · pad %d · note %d · factory: %s",
                 ed->patch.name, ed->sel_pad + 1, 84 + ed->sel_pad,
                 pd_engine_factory_pad_name(prog, ed->sel_pad));
        pd_fb_text(&fb, dx + 220, dy + 26, 12.0f, C_DIM, sub);
        pd_fb_text(&fb, dx + 16, dy + 46, 11.5f, C_FAINT,
                   "Describe the instrument: shape, size, alloy and skin decide the sound. The same physical model runs in the firmware.");
        draw_button(&fb, ed, (PdRect){ dx + ED_PD_W - 44, dy + 8, 36, 28 }, "X", 1);

        /* category chips */
        {
            static const char *const cats[5] = { "Drums", "Cymbals", "Metals", "Percussion", "Custom" };
            int ci;
            for (ci = 0; ci < 5; ci++)
            {
                float cx = dx + 16 + ci * 76;
                PdRect r = { cx, dy + 58, 68, 26 };
                int on = fam == ci;
                pd_fb_fill_round(&fb, r, 13, on ? 0xFF7AC74F : C_BTN);
                pd_fb_border_round(&fb, r, 13, 1, on ? 0xFF7AC74F : C_EDGE);
                pd_fb_text_align(&fb, r, 11.5f, on ? 0xFF14200A : C_TEXT, 1, cats[ci]);
            }
        }

        /* instrument list (left): all registry instruments in the
           selected category, A-Z */
        {
            int cat = (fam == 1) ? 1 : (fam == 2) ? 2 : (fam == 3) ? 3 : 0;
            int count = pd_editor_inst_category_count(cat);
            float ly0 = dy + 92;
            int row;
            pd_fb_fill_round(&fb, (PdRect){ dx + 12, ly0 - 4, 248, 454 }, 6, C_PANEL2);
            pd_fb_border_round(&fb, (PdRect){ dx + 12, ly0 - 4, 248, 454 }, 6, 1, C_EDGE);
            for (row = 0; row < 15; row++)
            {
                int nth = ed->phys_scroll + row;
                int inst = pd_editor_inst_for_category(cat, nth);
                float ry = ly0 + row * 30.0f;
                PdRect r;
                const char *nm;
                int on;
                if (inst < 0) break;
                nm = pd_editor_inst_name(inst);
                r.x = dx + 16; r.y = ry; r.w = 240; r.h = 26;
                on = (inst == ed->phys_registry);
                if (on)
                {
                    pd_fb_fill_round(&fb, r, 5, C_BTN_HOV);
                    pd_fb_border_round(&fb, r, 5, 1.5f, 0xFF7AC74F);
                }
                pd_fb_text(&fb, r.x + 10, ry + 18, 12.0f, on ? C_TEXT : C_DIM, nm);
            }
            /* scrollbar */
            if (count > 15)
            {
                float th = 448.0f * 15.0f / (float)count;
                float ty = ly0 + (448.0f - th) * (float)ed->phys_scroll / (float)(count - 15 > 0 ? count - 15 : 1);
                pd_fb_fill_round(&fb, (PdRect){ dx + 16 + 240 - 6, ty, 4, th }, 2, C_FAINT);
            }
        }

        /* right column (scrolled) */
        top = dy + 92;
        bot = dy + ED_PD_H - 56;
        {
            if (ed->phys_rscroll > ed_phys_max_scroll(fam)) ed->phys_rscroll = ed_phys_max_scroll(fam);
            if (ed->phys_rscroll < 0) ed->phys_rscroll = 0;
            float fy = dy + 92 - (float)ed->phys_rscroll;
            float gx = dx + 272;   /* controls left edge (4 knob columns of 102px) */
            float rx = dx + 390;   /* title/dropdown field left edge (label at gx) */
            char line[160];
            /* pad title */
            if (fy + 28 > top && fy < bot)
            {
                pd_fb_text(&fb, gx, fy + 18, 12.0f, C_DIM, "Pad title:");
                draw_text_field(&fb, ed, (PdRect){ rx, fy, 290, 28 }, ed->pad_title_buf, ed->focus == TF_PADTITLE, 12.0f,
                                pd_editor_pad_display_name(ed, ed->sel_pad));
                pd_fb_text(&fb, rx, fy + 42, 10.5f, C_FAINT, "");
            }
            fy += 32;
            if (fam == 0 || fam == 2)
            {
                static const int gf[8] = { DF_GW, DF_GH, DF_GD, DF_WALL, DF_TENSION, DF_DAMP, DF_STRIKE, DF_WIRES };
                int gi;
                float mn, mx, v;
                char vb[24];
                if (fy + 28 > top && fy < bot)
                {
                    PdRect r = { rx, fy, 290, 28 };
                    pd_fb_text(&fb, gx, fy + 18, 12.0f, C_DIM, "Shape:");
                    pd_fb_fill_round(&fb, r, 5, C_PANEL2); pd_fb_border_round(&fb, r, 5, 1, C_EDGE);
                    pd_fb_text_align(&fb, (PdRect){ r.x + 10, r.y, r.w - 30, r.h }, 12.5f, C_TEXT, 0, pd_engine_shape_name((int)ed->cur.geo.shape));
                }
                fy += 32;
                if (fy + 28 > top && fy < bot)
                {
                    PdRect r = { rx, fy, 290, 28 };
                    pd_fb_text(&fb, gx, fy + 18, 12.0f, C_DIM, "Material:");
                    pd_fb_fill_round(&fb, r, 5, C_PANEL2); pd_fb_border_round(&fb, r, 5, 1, C_EDGE);
                    pd_fb_text_align(&fb, (PdRect){ r.x + 10, r.y, r.w - 30, r.h }, 12.5f, C_TEXT, 0, pd_engine_material_name((int)ed->cur.geo.material));
                }
                fy += 32;
                {
                    float grid_top = fy + 12;
                    for (gi = 0; gi < 8; gi++)
                    {
                        float kcx, ktop;
                        ed_knob_grid_pos(gx, grid_top, ED_PHYS_KNOB_COLS, ED_PHYS_KNOB_CELL_W, ED_PHYS_KNOB_R, gi, &kcx, &ktop);
                        if (ktop >= top && ktop < bot)
                        {
                            pd_editor_field_range(ed, gf[gi], &mn, &mx);
                            v = pd_editor_field_get(ed, gf[gi]);
                            fmt_field_value(ed, gf[gi], vb, (int)sizeof vb);
                            draw_knob_cell(&fb, ed, kcx, ktop, ED_PHYS_KNOB_R, pd_editor_field_label(gf[gi]), vb, slider_t(v, mn, mx, 0), 1);
                        }
                    }
                    fy = grid_top + 2.0f * ed_knob_grid_step(ED_PHYS_KNOB_R);
                }
            }
            else if (fam == 1)
            {
                static const int cf[5] = { DF_CYMDIAM, DF_CYMTHICK, DF_CYMBELL, DF_CYMWASH, DF_CYMSTRIKE };
                int gi;
                float mn, mx, v;
                char vb[24];
                if (fy + 28 > top && fy < bot)
                {
                    PdRect r = { rx, fy, 290, 28 };
                    pd_fb_text(&fb, gx, fy + 18, 12.0f, C_DIM, "Profile:");
                    pd_fb_fill_round(&fb, r, 5, C_PANEL2); pd_fb_border_round(&fb, r, 5, 1, C_EDGE);
                    pd_fb_text_align(&fb, (PdRect){ r.x + 10, r.y, r.w - 30, r.h }, 12.5f, C_TEXT, 0, pd_engine_cym_profile_name(ed->cur.cym.profile));
                }
                fy += 32;
                if (fy + 28 > top && fy < bot)
                {
                    PdRect r = { rx, fy, 290, 28 };
                    pd_fb_text(&fb, gx, fy + 18, 12.0f, C_DIM, "Alloy:");
                    pd_fb_fill_round(&fb, r, 5, C_PANEL2); pd_fb_border_round(&fb, r, 5, 1, C_EDGE);
                    pd_fb_text_align(&fb, (PdRect){ r.x + 10, r.y, r.w - 30, r.h }, 12.5f, C_TEXT, 0, pd_engine_cym_material_name(ed->cur.cym.material));
                }
                fy += 32;
                {
                    float grid_top = fy + 12;
                    for (gi = 0; gi < 5; gi++)
                    {
                        float kcx, ktop;
                        ed_knob_grid_pos(gx, grid_top, ED_PHYS_KNOB_COLS, ED_PHYS_KNOB_CELL_W, ED_PHYS_KNOB_R, gi, &kcx, &ktop);
                        if (ktop >= top && ktop < bot)
                        {
                            pd_editor_field_range(ed, cf[gi], &mn, &mx);
                            v = pd_editor_field_get(ed, cf[gi]);
                            fmt_field_value(ed, cf[gi], vb, (int)sizeof vb);
                            draw_knob_cell(&fb, ed, kcx, ktop, ED_PHYS_KNOB_R, pd_editor_field_label(cf[gi]), vb, slider_t(v, mn, mx, 0), 1);
                        }
                    }
                    fy = grid_top + 2.0f * ed_knob_grid_step(ED_PHYS_KNOB_R);
                }
            }
            else
            {
                static const int pf[3] = { DF_PERCSIZE, DF_PERCDAMP, DF_PERCSTRIKE };
                int gi;
                float mn, mx, v;
                char vb[24];
                static const char *const mats[4] = { "Gourd", "Wood", "Metal", "Clay" };
                if (fy + 28 > top && fy < bot)
                {
                    PdRect r = { rx, fy, 290, 28 };
                    pd_fb_text(&fb, gx, fy + 18, 12.0f, C_DIM, "Material:");
                    pd_fb_fill_round(&fb, r, 5, C_PANEL2); pd_fb_border_round(&fb, r, 5, 1, C_EDGE);
                    pd_fb_text_align(&fb, (PdRect){ r.x + 10, r.y, r.w - 30, r.h }, 12.5f, C_TEXT, 0,
                                     (ed->phys_perc_material >= 0 && ed->phys_perc_material < 4) ? mats[ed->phys_perc_material] : "");
                }
                fy += 32;
                {
                    float grid_top = fy + 12;
                    for (gi = 0; gi < 3; gi++)
                    {
                        float kcx, ktop;
                        ed_knob_grid_pos(gx, grid_top, ED_PHYS_KNOB_COLS, ED_PHYS_KNOB_CELL_W, ED_PHYS_KNOB_R, gi, &kcx, &ktop);
                        if (ktop >= top && ktop < bot)
                        {
                            pd_editor_field_range(ed, pf[gi], &mn, &mx);
                            v = pd_editor_field_get(ed, pf[gi]);
                            fmt_field_value(ed, pf[gi], vb, (int)sizeof vb);
                            draw_knob_cell(&fb, ed, kcx, ktop, ED_PHYS_KNOB_R, pd_editor_field_label(pf[gi]), vb, slider_t(v, mn, mx, 0), 1);
                        }
                    }
                    fy = grid_top + 1.0f * ed_knob_grid_step(ED_PHYS_KNOB_R);
                }
            }
            /* derived parameters: one square tile per value (firmware-style) */
            fy += 6;
            if (fy + 20 > top && fy < bot)
                pd_fb_text(&fb, gx, fy + 14, 11.5f, C_DIM, "Derived parameters");
            fy += 18;
            {
                static const char *const geo_labels[8] = { "Pitch", "Body", "Decay", "Brightness", "Attack", "Mode 1", "Mode 2", "Mode 3" };
                static const char *const cym_labels[5] = { "Pitch scale", "Wash T60", "Sparkle", "Brightness", "Metallic" };
                static const char *const perc_labels[3] = { "Pitch", "Decay", "Voice" };
                const char *const *labels = geo_labels;
                char values[8][24];
                int ntiles = 8, ti;
                if (fam == 1)
                {
                    PDCymParams cp;
                    pd_engine_cym_derived(&ed->cur.cym, &cp);
                    labels = cym_labels; ntiles = 5;
                    snprintf(values[0], 24, "x%.2f", (double)cp.fMul);
                    snprintf(values[1], 24, "%.2f s", (double)cp.midT60);
                    snprintf(values[2], 24, "%.2f s", (double)cp.hiT60);
                    snprintf(values[3], 24, "%.2f", (double)cp.brightness);
                    snprintf(values[4], 24, "%.2f", (double)cp.metallic);
                }
                else if (fam == 3)
                {
                    labels = perc_labels; ntiles = 3;
                    snprintf(values[0], 24, "%.0f Hz", (double)ed->cur.freq);
                    snprintf(values[1], 24, "%.2f s", (double)ed->cur.p1);
                    snprintf(values[2], 24, "%s", pd_engine_kind_name(ed->cur.kind));
                }
                else
                {
                    PDAcousticParams ap;
                    pd_engine_geom_derived(&ed->cur.geo, &ap);
                    snprintf(values[0], 24, "%.1f Hz", (double)ap.pitchHz);
                    snprintf(values[1], 24, "%.1f Hz", (double)ap.bodyHz);
                    snprintf(values[2], 24, "%.2f s", (double)ap.t60);
                    snprintf(values[3], 24, "%.2f", (double)ap.brightness);
                    snprintf(values[4], 24, "%.2f", (double)ap.attack);
                    snprintf(values[5], 24, "%.0f Hz", (double)ap.mode1);
                    snprintf(values[6], 24, "%.0f Hz", (double)ap.mode2);
                    snprintf(values[7], 24, "%.0f Hz", (double)ap.mode3);
                }
                for (ti = 0; ti < ntiles; ti++)
                {
                    PdRect tr = { gx + (float)(ti % 4) * 102.0f, fy + (float)(ti / 4) * 40.0f, 94, 34 };
                    if (tr.y + tr.h > top && tr.y < bot)
                        draw_derived_tile(&fb, tr, labels[ti], values[ti]);
                }
                fy += (float)(((ntiles + 3) / 4) * 40 - 6);
            }
            /* mix */
            fy += 4;
            if (fy + 20 > top && fy < bot)
                pd_fb_text(&fb, gx, fy + 14, 11.5f, C_DIM, "Mix");
            fy += 18;
            /* preset description right under the Mix heading (extra
               details). Fixed 58px reserve (gap + 3 lines) so the Mix
               knob hit-testing in pd_editor.c skips it exactly. */
            {
                const char *desc = "";
                float desc_top = fy + 6;
                if (fam == 0 && ed->phys_item >= 0 && ed->phys_item < PD_DRUM_ITEM_COUNT) desc = PD_DRUM_ITEMS[ed->phys_item].desc;
                else if (fam == 2 && ed->phys_item >= 0 && ed->phys_item < PD_METAL_ITEM_COUNT) desc = PD_METAL_ITEMS[ed->phys_item].desc;
                else if (fam == 1 && ed->phys_item >= 0 && ed->phys_item < PD_CYM_ITEM_COUNT) desc = PD_CYM_ITEMS[ed->phys_item].desc;
                else if (fam == 3 && ed->phys_item >= 0 && ed->phys_item < PD_PERC_ITEM_COUNT) desc = PD_PERC_ITEMS[ed->phys_item].desc;
                if (desc && desc[0])
                {
                    const float desc_w = 408.0f;
                    char dlines[6][160];
                    int nlines = 0;
                    const char *p = desc;
                    while (*p && nlines < 6)
                    {
                        int n = 0;
                        float w = 0.0f;
                        while (*p && n < 150)
                        {
                            char word[64];
                            int wn = 0;
                            float ww;
                            while (p[wn] && p[wn] != ' ' && wn < 60) { word[wn] = p[wn]; wn++; }
                            word[wn] = 0;
                            ww = pd_text_width(word, 11.5f) + (n > 0 ? pd_text_width(" ", 11.5f) : 0.0f);
                            if (n > 0 && w + ww > desc_w) break;
                            if (n > 0) { dlines[nlines][n++] = ' '; w += pd_text_width(" ", 11.5f); }
                            memcpy(dlines[nlines] + n, word, (size_t)wn);
                            n += wn; w += ww - (n > wn ? pd_text_width(" ", 11.5f) : 0.0f);
                            p += wn;
                            while (*p == ' ') p++;
                            if (w > desc_w) break;
                        }
                        dlines[nlines][n] = 0;
                        nlines++;
                        if (!*p) break;
                    }
                    if (nlines > 0)
                    {
                            int li;
                            for (li = 0; li < nlines; li++)
                            {
                                float ly2 = desc_top + 11 + (float)li * 14.0f;
                                if (ly2 >= top && ly2 <= bot)
                                    pd_fb_text(&fb, gx, ly2, 11.5f, C_FAINT, dlines[li]);
                            }
                    }
                }
                fy = desc_top + 38.0f;   /* +10 gap above = 58px reserve total */
            }
            {
                static const int mf[3] = { DF_PAN, DF_LEVEL, DF_ENS };
                static const char *const ml[3] = { "Pan", "Level", "Ensemble" };
                int mi;
                float mn, mx, v;
                char vb[24];
                {
                    float grid_top = fy + 12;
                    for (mi = 0; mi < 3; mi++)
                    {
                        float kcx, ktop;
                        ed_knob_grid_pos(gx, grid_top, ED_PHYS_KNOB_COLS, ED_PHYS_KNOB_CELL_W, ED_PHYS_KNOB_R, mi, &kcx, &ktop);
                        if (ktop >= top && ktop < bot)
                        {
                            pd_editor_field_range(ed, mf[mi], &mn, &mx);
                            v = pd_editor_field_get(ed, mf[mi]);
                            fmt_field_value(ed, mf[mi], vb, (int)sizeof vb);
                            draw_knob_cell(&fb, ed, kcx, ktop, ED_PHYS_KNOB_R, ml[mi], vb, slider_t(v, mn, mx, 0), 1);
                        }
                    }
                    fy = grid_top + 1.0f * ed_knob_grid_step(ED_PHYS_KNOB_R);
                }
            }
        }

        /* right-column scrollbar: shows when content extends below the
           fold (all families) and can be dragged/ clicked */
        {
            int maxs = ed_phys_max_scroll(fam);
            if (maxs > 0)
            {
                float bh = bot - top;
                float th = bh * bh / (float)(maxs + bh);
                float ty;
                if (th < 24.0f) th = 24.0f;
                if (th > bh) th = bh;
                ty = top + (bh - th) * (float)ed->phys_rscroll / (float)maxs;
                pd_fb_fill_round(&fb, (PdRect){ dx + ED_PD_W - 14, top, 5, bh }, 2, C_TRACK);
                pd_fb_fill_round(&fb, (PdRect){ dx + ED_PD_W - 14, ty, 5, th }, 2, C_FAINT);
            }
        }

        /* actions */
        draw_button_hot(&fb, ed, (PdRect){ dx + 16, dy + ED_PD_H - 48, 110, 32 }, "AUDITION");
        draw_button(&fb, ed, (PdRect){ dx + 132, dy + ED_PD_H - 48, 150, 32 }, "RESET TO DEFAULTS", 1);
        draw_button(&fb, ed, (PdRect){ dx + 288, dy + ED_PD_H - 48, 150, 32 }, "ORIGINAL SOUND", 1);
        draw_button(&fb, ed, (PdRect){ dx + 444, dy + ED_PD_H - 48, 140, 32 }, "LOW-LEVEL EDIT", 1);
        draw_button(&fb, ed, (PdRect){ dx + ED_PD_W - 100, dy + ED_PD_H - 48, 84, 32 }, "CLOSE", 1);
    }

    /* ---- file browser overlay ---- */
    if (ed->fb_mode != FB_NONE)
    {
        PdRect panel = { ED_FB_X, ED_FB_Y, ED_FB_W, ED_FB_H };
        float list_x = ED_FB_X + 16, list_y = ED_FB_Y + 120;
        float list_w = ED_FB_W - 32;
        int visible = (ED_FB_H - 58 - 120) / 22;
        int vi2;
        pd_fb_fill(&fb, (PdRect){ 0, 0, ED_W, ED_H }, pd_rgba(0, 0, 0, 150));
        pd_fb_fill_round(&fb, panel, 8, C_PANEL);
        pd_fb_border_round(&fb, panel, 8, 1.5f, C_ACCENT);
        pd_fb_text(&fb, panel.x + 16, panel.y + 27, 15.0f, C_TEXT,
                   ed->fb_mode == FB_IMPORT ? "Import patch (.pd)" :
                   (ed->fb_mode == FB_EXPORT_JSON ? "Export patch (.pd, JSON)" :
                                                    "Export patch (.pd, firmware binary)"));
        draw_button(&fb, ed, (PdRect){ ED_FB_X + ED_FB_W - 40, ED_FB_Y + 8, 32, 28 }, "X", 1);
        pd_fb_text(&fb, list_x, ED_FB_Y + 60, 11.5f, C_DIM, "Folder");
        draw_text_field(&fb, ed, (PdRect){ list_x, ED_FB_Y + 48, list_w, 26 }, ed->fb_dir,
                        ed->focus == TF_FBDIR, 12.0f, NULL);
        pd_fb_text(&fb, list_x, ED_FB_Y + 94, 11.5f, C_DIM,
                   ed->fb_mode == FB_IMPORT ? "File" : "File name");
        draw_text_field(&fb, ed, (PdRect){ list_x, ED_FB_Y + 82, list_w, 26 }, ed->fb_name,
                        ed->focus == TF_FBFNAME, 12.0f, NULL);
        pd_fb_fill_round(&fb, (PdRect){ list_x - 4, list_y - 4, list_w + 8, visible * 22 + 8 }, 6, C_PANEL2);
        pd_fb_border_round(&fb, (PdRect){ list_x - 4, list_y - 4, list_w + 8, visible * 22 + 8 }, 6, 1, C_EDGE);
        for (vi2 = 0; vi2 < visible; vi2++)
        {
            int idx = ed->fb_scroll + vi2;
            float ry = list_y + vi2 * 22.0f;
            const PdDirEntry *e;
            char label[272];
            if (idx >= ed->fb_count) break;
            e = &ed->fb_entries[idx];
            if (idx == ed->fb_sel)
                pd_fb_fill(&fb, (PdRect){ list_x - 2, ry, list_w + 4, 20 }, C_BTN_HOV);
            if (e->is_dir) snprintf(label, sizeof label, "%s/", e->name);
            else snprintf(label, sizeof label, "%s", e->name);
            pd_fb_text(&fb, list_x + 6, ry + 15, 12.0f,
                       e->is_dir ? C_ACCENT : C_TEXT, label);
        }
        draw_button(&fb, ed, (PdRect){ ED_FB_X + ED_FB_W - 220, ED_FB_Y + ED_FB_H - 48, 100, 34 },
                    ed->fb_mode == FB_IMPORT ? "Import" : "Export", 1);
        draw_button(&fb, ed, (PdRect){ ED_FB_X + ED_FB_W - 110, ED_FB_Y + ED_FB_H - 48, 94, 34 },
                    "Cancel", 1);
    }

    /* ---- Copy preset dialog ---- */
    if (ed->dialog == DLG_COPY)
    {
        float dx = ED_CP_X, dy = ED_CP_Y;
        pd_fb_fill(&fb, (PdRect){ 0, 0, ED_W, ED_H }, pd_rgba(0, 0, 0, 150));
        pd_fb_fill_round(&fb, (PdRect){ dx, dy, ED_CP_W, ED_CP_H }, 10, C_PANEL);
        pd_fb_border_round(&fb, (PdRect){ dx, dy, ED_CP_W, ED_CP_H }, 10, 2, C_ACCENT);
        pd_fb_text(&fb, dx + 16, dy + 28, 15.0f, C_ACCENT, "COPY PRESET");
        draw_button(&fb, ed, (PdRect){ dx + ED_CP_W - 44, dy + 8, 36, 28 }, "X", 1);
        pd_fb_text(&fb, dx + 16, dy + 70, 12.0f, C_DIM, "New name");
        draw_text_field(&fb, ed, (PdRect){ dx + 110, dy + 52, 260, 28 }, ed->copy_name_buf, ed->focus == TF_COPYNAME, 12.0f, NULL);
        pd_fb_text(&fb, dx + 16, dy + 110, 12.0f, C_DIM, "Category");
        {
            PdRect r = { dx + 110, dy + 92, 260, 28 };
            const char *txt = ed->copy_category < 0 ? "Same category" : pd_patch_category_name(ed->copy_category);
            pd_fb_fill_round(&fb, r, 5, C_PANEL2);
            pd_fb_border_round(&fb, r, 5, 1, C_EDGE);
            pd_fb_text_align(&fb, (PdRect){ r.x + 10, r.y, r.w - 34, r.h }, 12.5f, C_TEXT, 0, txt);
            pd_fb_text(&fb, r.x + r.w - 22, r.y + 19, 12.0f, C_DIM, "\xE2\x96\xBC");
        }
        draw_button_hot(&fb, ed, (PdRect){ dx + 110, dy + 132, 120, 32 }, "COPY");
        draw_button(&fb, ed, (PdRect){ dx + 240, dy + 132, 120, 32 }, "CANCEL", 1);
    }

    if (ed->dd_open != DD_NONE) draw_dropdown_list(&fb, ed);

    if (fb.raylib) pd_raylib_end(pixels, fb_width, fb_height);
}
