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
#include "gui/pd_font.h"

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
static const uint32_t C_PAD      = 0xFF2B3038;
static const uint32_t C_PAD_SEL  = 0xFF454032;
static const uint32_t C_BTN      = 0xFF303742;
static const uint32_t C_BTN_HOV  = 0xFF3B4452;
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

void pd_fb_blend_pixel(PdFB *fb, int x, int y, uint32_t color, float alpha)
{
    uint32_t dst, r, g, b, sr, sg, sb;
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

void pd_fb_fill_round(PdFB *fb, PdRect r, float rad, uint32_t color)
{
    fb_round_common(fb, r, rad, 0, color, 0);
}

void pd_fb_border_round(PdFB *fb, PdRect r, float rad, float width, uint32_t color)
{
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

float pd_text_width(const char *s, float size)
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

void pd_fb_text(PdFB *fb, float x, float y_baseline, float size, uint32_t color, const char *s)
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

void pd_fb_text_align(PdFB *fb, PdRect r, float size, uint32_t color, int align, const char *s)
{
    float tw = pd_text_width(s, size);
    float x = r.x;
    float baseline = r.y + r.h * 0.5f + size * 0.36f;
    if (align == 1) x = r.x + (r.w - tw) * 0.5f;
    else if (align == 2) x = r.x + r.w - tw;
    pd_fb_text(fb, x, baseline, size, color, s);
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

static void draw_stepper(PdFB *fb, float x, float y, float w, float h, const char *center_text,
                         uint32_t text_color, int arrow_w)
{
    PdRect r = { x, y, w, h };
    pd_fb_fill_round(fb, r, 5, C_PANEL2);
    pd_fb_border_round(fb, r, 5, 1, C_EDGE);
    /* left/right arrow zones */
    {
        PdRect la = { x, y, (float)arrow_w, h };
        PdRect ra = { x + w - arrow_w, y, (float)arrow_w, h };
        pd_fb_text_align(fb, la, 12.0f, C_DIM, 1, "\xE2\x97\x80");   /* ◀ */
        pd_fb_text_align(fb, ra, 12.0f, C_DIM, 1, "\xE2\x96\xB6");   /* ▶ */
    }
    {
        PdRect mid = { x + arrow_w, y, w - 2.0f * arrow_w, h };
        pd_fb_text_align(fb, mid, 12.5f, text_color, 1, center_text);
    }
}

static void draw_slider(PdFB *fb, float x, float y, float w, float h,
                        const char *label, const char *value, float t, int enabled)
{
    float tx0 = x + 70, tx1 = x + w - 56;
    float ty = y + h * 0.5f;
    float hx = tx0 + (tx1 - tx0) * t;
    uint32_t lab_col = enabled ? C_DIM : C_FAINT;
    uint32_t val_col = enabled ? C_TEXT : C_FAINT;
    /* label */
    pd_fb_text(fb, x + 2, y + h * 0.5f + 4.5f, 11.5f, lab_col, label);
    /* track */
    pd_fb_fill_round(fb, (PdRect){ tx0, ty - 3, tx1 - tx0, 6 }, 3, C_TRACK);
    if (t > 0.001f)
        pd_fb_fill_round(fb, (PdRect){ tx0, ty - 3, (hx - tx0) > 6 ? hx - tx0 : 6, 6 }, 3,
                         enabled ? C_ACCENT : 0xFF7A5A33);
    /* handle */
    pd_fb_fill_round(fb, (PdRect){ hx - 5, ty - 5, 10, 10 }, 5, enabled ? C_TEXT : C_FAINT);
    /* value */
    {
        PdRect vr = { x + w - 52, y, 52, h };
        pd_fb_text_align(fb, vr, 11.5f, val_col, 2, value);
    }
}

static void draw_text_field(PdFB *fb, PdEditor *ed, PdRect r, const char *text, int focused, float size)
{
    pd_fb_fill_round(fb, r, 4, C_PANEL2);
    pd_fb_border_round(fb, r, 4, focused ? 1.5f : 1.0f, focused ? C_ACCENT : C_EDGE);
    {
        float tw = pd_text_width(text, size);
        const char *draw_from = text;
        /* scroll long text from the right when focused */
        while (tw > r.w - 10 && draw_from[0])
        {
            const char *before = draw_from;
            (void)utf8_next(&draw_from);
            if (draw_from == before) break;
            tw = pd_text_width(draw_from, size);
        }
        pd_fb_text(fb, r.x + 6, r.y + r.h * 0.5f + size * 0.36f, size, C_TEXT, draw_from);
        if (focused && (ed->tick_count / 16) % 2 == 0)
        {
            float cx = r.x + 6 + pd_text_width(draw_from, size) + 1;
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

static const char *pd_kind_short(int kind)
{
    switch (kind)
    {
    case 0: return "factory";
    case 1: return "Kick";
    case 2: return "Snare";
    case 3: return "Clap";
    case 4: return "Hat closed";
    case 5: return "Hat open";
    case 6: return "Cymbal";
    case 7: return "Skin";
    case 8: return "Wood";
    case 9: return "Metal";
    case 10: return "Shaker";
    case 11: return "Bar";
    case 12: return "Membrane";
    case 13: return "Guiro";
    case 14: return "Whistle";
    case 15: return "Cuica";
    case 16: return "Geometry";
    case 17: return "Phys cymbal";
    default: return "Membrane";
    }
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
    case DF_PAN:
        if (v < -0.02f) snprintf(out, (size_t)max, "L%d", (int)(-v * 100.0f + 0.5f));
        else if (v > 0.02f) snprintf(out, (size_t)max, "R%d", (int)(v * 100.0f + 0.5f));
        else snprintf(out, (size_t)max, "C");
        break;
    case DF_GW: case DF_GH: case DF_GD: fmt_f(out, max, v, 1); break;
    case DF_WALL: fmt_f(out, max, v, 1); break;
    case DF_CYMDIAM: fmt_f(out, max, v, 1); break;
    case DF_CYMTHICK: fmt_f(out, max, v, 2); break;
    default: fmt_f(out, max, v, 2); break;
    }
}

static const char *field_label(int field)
{
    switch (field)
    {
    case DF_FREQ: return "Freq";
    case DF_P1: return "P1";
    case DF_P2: return "P2";
    case DF_PAN: return "Pan";
    case DF_LEVEL: return "Level";
    case DF_ENS: return "Ensemble";
    case DF_GW: return "Width";
    case DF_GH: return "Height";
    case DF_GD: return "Depth";
    case DF_WALL: return "Wall";
    case DF_TENSION: return "Tension";
    case DF_DAMP: return "Damping";
    case DF_STRIKE: return "Strike";
    case DF_WIRES: return "Wires";
    case DF_CYMDIAM: return "Diameter";
    case DF_CYMTHICK: return "Thick";
    case DF_CYMBELL: return "Bell";
    case DF_CYMWASH: return "Wash";
    case DF_CYMSTRIKE: return "Strike";
    default: return "";
    }
}



/* ---- main draw ------------------------------------------------------------------- */

void pd_editor_draw(PdEditor *ed, uint32_t *pixels, int fb_width, int fb_height)
{
    PdFB fb;
    float lx, ly;
    int prog, i;
    char buf[128];

    if (!ed || !pixels || fb_width <= 0 || fb_height <= 0) return;
    fb.px = pixels; fb.w = fb_width; fb.h = fb_height;
    fb.sx = (float)fb_width / (float)ED_W;
    fb.sy = (float)fb_height / (float)ED_H;

    pd_editor_sync_params(ed);
    prog = (int)ed->params[PD_PAR_PROGRAM];
    lx = pd_editor_to_logical_x(ed, ed->mouse_x);
    ly = pd_editor_to_logical_y(ed, ed->mouse_y);
    (void)lx; (void)ly;

    /* background */
    pd_fb_fill(&fb, (PdRect){ 0, 0, ED_W, ED_H }, C_BG);

    /* ---- header ---- */
    pd_fb_text(&fb, 10, 25, 13.5f, C_TEXT, "PHYSICAL DRUMMER");
    draw_text_field(&fb, ed, (PdRect){ ED_HDR_NAME_X, ED_HDR_NAME_Y, ED_HDR_NAME_W, ED_HDR_NAME_H },
                    ed->patch_name_buf, ed->focus == TF_PATCHNAME, 13.0f);
    if (pd_instance_is_dirty(ed->inst))
        pd_fb_text(&fb, ED_HDR_NAME_X + ED_HDR_NAME_W + 6, 24, 12.0f, C_ACCENT, "\xE2\x97\x8F");
    draw_stepper(&fb, ED_CAT_X, ED_HDR_NAME_Y, ED_CAT_W, ED_HDR_NAME_H,
                 pd_patch_category_name(ed->patch.category), C_TEXT, 30);
    if (ed->status_ticks > 0 && ed->status[0])
    {
        PdRect sr = { 606, 6, 264, 20 };
        pd_fb_text_align(&fb, sr, 11.5f, C_DIM, 2, ed->status);
    }

    /* ---- program row ---- */
    pd_fb_text(&fb, 10, ED_PROG_Y + 19, 12.0f, C_DIM, "PROGRAM");
    draw_stepper(&fb, ED_PROG_X, ED_PROG_Y, ED_PROG_W, 28, pd_engine_program_name(prog), C_TEXT, 34);
    draw_button(&fb, ed, (PdRect){ ED_BTN_IMPORT_X, ED_BTN_Y, ED_BTN_IMPORT_W, ED_BTN_H }, "Import .pd", 1);
    draw_button(&fb, ed, (PdRect){ ED_BTN_EXPORT_X, ED_BTN_Y, ED_BTN_EXPORT_W, ED_BTN_H }, "Export .pd", 1);
    draw_button(&fb, ed, (PdRect){ ED_BTN_FW_X, ED_BTN_Y, ED_BTN_FW_W, ED_BTN_H }, "Export FW", 1);

    /* ---- pads ---- */
    pd_fb_text(&fb, 10, 88, 12.0f, C_DIM, "PADS");
    pd_fb_text(&fb, 52, 88, 11.0f, C_FAINT, "click, or keys 1234 QWER ASDF ZXCV");
    for (i = 0; i < 16; i++)
    {
        int col = i % 4, row = i / 4;
        float x = ED_PADS_X0 + col * (ED_PAD_W + ED_PAD_GAP);
        float y = ED_PADS_Y0 + row * (ED_PAD_H + ED_PAD_GAP);
        PdRect r = { x, y, ED_PAD_W, ED_PAD_H };
        int sel = i == ed->sel_pad;
        const char *custom = ed->patch.padNames[i];
        const char *label;
        const char *kind_label;
        char numbuf[4];
        PDDesignSlot fs;
        int kind;

        pd_fb_fill_round(&fb, r, 7, sel ? C_PAD_SEL : C_PAD);
        pd_fb_border_round(&fb, r, 7, sel ? 2.0f : 1.0f, sel ? C_ACCENT : C_EDGE);
        if (ed->flash[i] > 0)
        {
            float t = (float)ed->flash[i] / 12.0f * 0.45f;
            int rr = (int)(0x2B + (255 - 0x2B) * t);
            int gg = (int)(0x30 + (255 - 0x30) * t);
            int bb = (int)(0x38 + (255 - 0x38) * t);
            pd_fb_fill_round(&fb, r, 7, pd_rgb(rr, gg, bb));
        }

        memset(&fs, 0, sizeof fs);
        pd_engine_factory_pad(prog, i, &fs);
        kind = ed->patch.slots[i].kind;
        kind_label = pd_kind_short(kind ? kind : (int)fs.kind);
        label = custom[0] ? custom : kind_label;

        snprintf(numbuf, sizeof numbuf, "%d", i + 1);
        pd_fb_text(&fb, x + 6, y + 16, 11.0f, sel ? C_ACCENT : C_FAINT, numbuf);
        {
            /* name: shrink, then truncate with ... to fit the cell */
            float size = 12.0f;
            char tmp[40];
            int n = 0;
            while (label[n] && n < (int)sizeof tmp - 4) { tmp[n] = label[n]; n++; }
            tmp[n] = 0;
            while (size > 10.0f && pd_text_width(tmp, size) > r.w - 8) size -= 0.5f;
            while (n > 3 && pd_text_width(tmp, size) > r.w - 8)
            {
                tmp[--n] = 0;
                memcpy(tmp + n, "...", 4);
            }
            pd_fb_text_align(&fb, (PdRect){ x + 2, y + 17, r.w - 4, 18 }, size, sel ? C_TEXT : C_DIM, 1, tmp);
        }
        pd_fb_text_align(&fb, (PdRect){ x + 2, y + r.h - 16, r.w - 4, 13 }, 10.0f, C_FAINT, 1,
                         kind ? pd_kind_short(kind) : "factory");
    }

    /* ---- designer (left column) ---- */
    snprintf(buf, sizeof buf, "DESIGNER - PAD %d", ed->sel_pad + 1);
    pd_fb_text(&fb, 10, 346, 12.0f, C_DIM, buf);
    {
        const char *kname = ed->cur.kind == 0 ? "Factory pad sound" : pd_engine_kind_name(ed->cur.kind);
        draw_stepper(&fb, 10, ED_KIND_Y, 274, 26, kname, C_TEXT, 30);
    }
    {
        static const int fields[6] = { DF_FREQ, DF_P1, DF_P2, DF_PAN, DF_LEVEL, DF_ENS };
        const KindSpec *ks = pd_editor_kind_spec(ed->cur.kind);
        for (i = 0; i < 6; i++)
        {
            int field = fields[i];
            float ry = ED_DSLIDER_Y0 + i * ED_SLIDER_ROW;
            int mode = (field == DF_P1) ? ks->p1mode : (field == DF_P2) ? ks->p2mode : 1;
            int shown = 1;
            if (field == DF_FREQ && !ks->freq_shown) shown = 0;
            if (mode == 2)
            {
                float v;
                const char *nm;
                char center[64];
                v = pd_editor_field_get(ed, field);
                nm = pd_editor_stepper_name(ed->cur.kind, field == DF_P1 ? 1 : 2, v);
                snprintf(center, sizeof center, "%s", nm[0] ? nm : "");
                pd_fb_text(&fb, 12, ry + 17, 12.0f, C_DIM, field_label(field));
                draw_stepper(&fb, 10 + 70, ry + 2, 274 - 70 - 52, ED_SLIDER_ROW - 4,
                             center, C_TEXT, 40);
            }
            else
            {
                float mn, mx, v;
                pd_editor_field_range_for_draw(ed, field, &mn, &mx);
                v = pd_editor_field_get(ed, field);
                fmt_field_value(ed, field, buf, (int)sizeof buf);
                (void)mn; (void)mx;
                draw_slider(&fb, 10, ry, 274, ED_SLIDER_ROW, field_label(field), buf,
                            slider_t(v, mn, mx, field == DF_FREQ || field == DF_P1), shown && mode != 0);
            }
        }
    }
    draw_text_field(&fb, ed, (PdRect){ 10, ED_PADNAME_Y, 170, 24 }, ed->pad_name_buf,
                    ed->focus == TF_PADNAME, 12.0f);
    draw_button(&fb, ed, (PdRect){ 188, ED_PADNAME_Y, 86, 24 }, "Factory", 1);

    /* ---- voice column ---- */
    pd_fb_text(&fb, 292, 88, 12.0f, C_DIM, "VOICE");
    {
        static const int vpar[12] =
        {
            PD_PAR_BRIGHTNESS, PD_PAR_DECAY, PD_PAR_HARDNESS, PD_PAR_METALLIC,
            PD_PAR_BODY, PD_PAR_BODY_Q, PD_PAR_HUMANIZE, PD_PAR_TUNE,
            PD_PAR_REVERB, PD_PAR_SPACE, PD_PAR_WIDTH, PD_PAR_TRANSPOSE
        };
        for (i = 0; i < 12; i++)
        {
            int id = vpar[i];
            const PdParamDef *d = pd_editor_param(ed, id);
            float ry = ED_VOICE_Y0 + i * ED_VOICE_ROW;
            float v = ed->params[id];
            if (id == PD_PAR_TUNE || id == PD_PAR_TRANSPOSE)
                snprintf(buf, sizeof buf, "%+.1f", (double)v);
            else
                fmt_f(buf, (int)sizeof buf, v, 2);
            draw_slider(&fb, 292, ry, 272, ED_VOICE_ROW, d ? d->name : "", buf,
                        d ? slider_t(v, d->min, d->max, 0) : 0.0f, 1);
        }
    }
    pd_fb_text(&fb, 292, 384, 12.0f, C_DIM, "OUTPUT");
    {
        const PdParamDef *d = pd_editor_param(ed, PD_PAR_MASTER);
        float v = ed->params[PD_PAR_MASTER];
        fmt_f(buf, (int)sizeof buf, v, 2);
        draw_slider(&fb, 292, ED_MASTER_Y, 272, ED_VOICE_ROW, "Master", buf,
                    d ? slider_t(v, d->min, d->max, 0) : 0.0f, 1);
    }
    /* octave stepper (zones must match pd_editor.c) */
    pd_fb_text(&fb, 294, ED_OCTAVE_Y + 16, 12.0f, C_DIM, "Octave");
    {
        PdRect lr = { 292 + 70, ED_OCTAVE_Y, 34, 24 };
        PdRect rr = { 292 + 272 - 90, ED_OCTAVE_Y, 34, 24 };
        char ob[8];
        snprintf(ob, sizeof ob, "%+d", (int)ed->params[PD_PAR_OCTAVE]);
        pd_fb_fill_round(&fb, lr, 5, C_PANEL2); pd_fb_border_round(&fb, lr, 5, 1, C_EDGE);
        pd_fb_fill_round(&fb, rr, 5, C_PANEL2); pd_fb_border_round(&fb, rr, 5, 1, C_EDGE);
        pd_fb_text_align(&fb, lr, 12.0f, C_DIM, 1, "\xE2\x97\x80");
        pd_fb_text_align(&fb, rr, 12.0f, C_DIM, 1, "\xE2\x96\xB6");
        pd_fb_text_align(&fb, (PdRect){ 292 + 104, ED_OCTAVE_Y, 70, 24 }, 13.0f, C_TEXT, 1, ob);
    }

    /* ---- geometry / cymbal / notes panel ---- */
    if (ed->cur.kind == 16 || ed->cur.kind == 17)
    {
        const char *title = ed->cur.kind == 16 ? "GEOMETRY DRUM - SIZE / SKIN / SHELL" : "PHYSICAL CYMBAL";
        pd_fb_text(&fb, 292, ED_GEO_TITLE_Y + 12, 12.0f, C_DIM, title);
    }
    else
    {
        pd_fb_text(&fb, 292, ED_GEO_TITLE_Y + 12, 12.0f, C_DIM, "DESIGNER NOTES");
    }
    if (ed->cur.kind == 16)
    {
        static const int gf[8] = { DF_GW, DF_GH, DF_GD, DF_WALL, DF_TENSION, DF_DAMP, DF_STRIKE, DF_WIRES };
        draw_stepper(&fb, 292, ED_GEO_STEP_Y, 132, 20, pd_engine_material_name((int)ed->cur.geo.material), C_TEXT, 26);
        draw_stepper(&fb, 432, ED_GEO_STEP_Y, 132, 20, pd_engine_shape_name((int)ed->cur.geo.shape), C_TEXT, 26);
        for (i = 0; i < 8; i++)
        {
            float mn, mx, v;
            pd_editor_field_range_for_draw(ed, gf[i], &mn, &mx);
            v = pd_editor_field_get(ed, gf[i]);
            fmt_field_value(ed, gf[i], buf, (int)sizeof buf);
            draw_slider(&fb, 292, ED_GEO_SLIDER_Y0 + i * ED_GEO_ROW, 272, ED_GEO_ROW,
                        field_label(gf[i]), buf, slider_t(v, mn, mx, 0), 1);
        }
    }
    else if (ed->cur.kind == 17)
    {
        static const int cf[5] = { DF_CYMDIAM, DF_CYMTHICK, DF_CYMBELL, DF_CYMWASH, DF_CYMSTRIKE };
        draw_stepper(&fb, 292, ED_GEO_STEP_Y, 132, 20, pd_engine_cym_profile_name(ed->cur.cym.profile), C_TEXT, 26);
        draw_stepper(&fb, 432, ED_GEO_STEP_Y, 132, 20, pd_engine_cym_material_name(ed->cur.cym.material), C_TEXT, 26);
        for (i = 0; i < 5; i++)
        {
            float mn, mx, v;
            pd_editor_field_range_for_draw(ed, cf[i], &mn, &mx);
            v = pd_editor_field_get(ed, cf[i]);
            fmt_field_value(ed, cf[i], buf, (int)sizeof buf);
            draw_slider(&fb, 292, ED_GEO_SLIDER_Y0 + i * ED_GEO_ROW, 272, ED_GEO_ROW,
                        field_label(cf[i]), buf, slider_t(v, mn, mx, 0), 1);
        }
    }
    else
    {
        const KindSpec *ks = pd_editor_kind_spec(ed->cur.kind);
        /* wrap help text on spaces */
        const char *s = ks->help;
        float wy = ED_GEO_STEP_Y + 14;
        while (s && *s)
        {
            char line[64];
            int n = 0;
            while (s[n] && n < (int)sizeof line - 1)
            {
                line[n] = s[n];
                n++;
                if (pd_text_width(line, 12.0f) > 260 && s[n] == ' ')
                {
                    n++;
                    break;
                }
            }
            line[n] = 0;
            pd_fb_text(&fb, 294, wy, 12.0f, C_DIM, line);
            s += n;
            wy += 18;
            if (wy > ED_H - 10) break;
        }
        if (ed->cur.kind == 0)
            pd_fb_text(&fb, 294, wy + 4, 11.5f, C_FAINT, "Adjust any control to make your own design.");
    }

    /* ---- GM instruments (right column) ---- */
    pd_fb_text(&fb, ED_GM_LIST_X, 88, 12.0f, C_DIM, "GM INSTRUMENTS");
    snprintf(buf, sizeof buf, "click to assign to pad %d", ed->sel_pad + 1);
    pd_fb_text(&fb, ED_GM_LIST_X + 128, 88, 11.0f, C_FAINT, buf);
    {
        PdRect list_r = { ED_GM_LIST_X, ED_GM_LIST_Y, ED_GM_LIST_W, ED_GM_LIST_H };
        int visible = (int)(ED_GM_LIST_H / ED_GM_ROW);
        int vi;
        pd_fb_fill_round(&fb, list_r, 6, C_PANEL);
        pd_fb_border_round(&fb, list_r, 6, 1, C_EDGE);
        /* current pad design, for match highlighting */
        for (vi = 0; vi < visible; vi++)
        {
            int idx = ed->gm_scroll + vi;
            float ry;
            int hot;
            char numbuf[8];
            if (idx >= 47) break;
            ry = ED_GM_LIST_Y + vi * ED_GM_ROW;
            hot = inside_logical(ed, lx, ly, ED_GM_LIST_X, ry, ED_GM_LIST_W - 8, ED_GM_ROW);
            if (hot)
                pd_fb_fill(&fb, (PdRect){ ED_GM_LIST_X + 2, ry + 1, ED_GM_LIST_W - 12, ED_GM_ROW - 2 }, C_PANEL2);
            snprintf(numbuf, sizeof numbuf, "%d", 35 + idx);
            pd_fb_text(&fb, ED_GM_LIST_X + 10, ry + 14.5f, 11.5f,
                       hot ? C_ACCENT : C_FAINT, numbuf);
            /* assigned? compare with current pad slot */
            {
                PDDesignSlot gm;
                int assigned = 0;
                if (pd_engine_gm_instrument(35 + idx, &gm) && ed->patch.slots[ed->sel_pad].kind == gm.kind)
                {
                    const PDStoredInstr *si = &ed->patch.slots[ed->sel_pad];
                    if (si->kind && fabsf(si->freq - gm.freq) < 0.01f &&
                        fabsf(si->p1 - gm.p1) < 0.001f && fabsf(si->p2 - gm.p2) < 0.001f)
                        assigned = 1;
                }
                pd_fb_text(&fb, ED_GM_LIST_X + 44, ry + 14.5f, 12.0f,
                           assigned ? C_ACCENT : (hot ? C_TEXT : C_DIM),
                           pd_engine_gm_name(35 + idx));
            }
        }
        /* scrollbar */
        {
            float track_h = ED_GM_LIST_H - 8;
            float thumb_h = track_h * (float)visible / 47.0f;
            float thumb_y = ED_GM_LIST_Y + 4 + (track_h - thumb_h) * (float)ed->gm_scroll / (float)(47 - visible > 0 ? 47 - visible : 1);
            pd_fb_fill_round(&fb, (PdRect){ ED_GM_LIST_X + ED_GM_LIST_W - 8, ED_GM_LIST_Y + 4, 4, track_h }, 2, C_TRACK);
            pd_fb_fill_round(&fb, (PdRect){ ED_GM_LIST_X + ED_GM_LIST_W - 8, thumb_y, 4, thumb_h }, 2, C_FAINT);
        }
    }

    /* ---- file browser overlay ---- */
    if (ed->fb_mode != FB_NONE)
    {
        PdRect panel = { ED_FB_X, ED_FB_Y, ED_FB_W, ED_FB_H };
        float list_x = ED_FB_X + 16, list_y = ED_FB_Y + 120;
        float list_w = ED_FB_W - 32;
        int visible = (ED_FB_H - 58 - 120) / 22;
        int vi;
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
                        ed->focus == TF_FBDIR, 12.0f);
        pd_fb_text(&fb, list_x, ED_FB_Y + 94, 11.5f, C_DIM,
                   ed->fb_mode == FB_IMPORT ? "File" : "File name");
        draw_text_field(&fb, ed, (PdRect){ list_x, ED_FB_Y + 82, list_w, 26 }, ed->fb_name,
                        ed->focus == TF_FBFNAME, 12.0f);
        /* entries */
        pd_fb_fill_round(&fb, (PdRect){ list_x - 4, list_y - 4, list_w + 8, visible * 22 + 8 }, 6, C_PANEL2);
        pd_fb_border_round(&fb, (PdRect){ list_x - 4, list_y - 4, list_w + 8, visible * 22 + 8 }, 6, 1, C_EDGE);
        for (vi = 0; vi < visible; vi++)
        {
            int idx = ed->fb_scroll + vi;
            float ry = list_y + vi * 22.0f;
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

    (void)C_WHITE;
    (void)C_ACCENT_BG;
}
