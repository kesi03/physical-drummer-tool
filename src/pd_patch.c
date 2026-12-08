/*
 * pd_patch.c - Physical Drummer patch data and .pd file formats.
 * See pd_patch.h. The binary layout, checksum and range cleaning mirror
 * apps/physical-drummer/firmware/physical-drummer/patch_manager.c so
 * files move between this plugin and the device without translation.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pd_patch.h"
#include "dsp/pd_math.h"
#include "dsp/presets.h"

#define PD_FACTORY_MASTER 0.90f

static const char *const PD_CTRL_NAMES[12] =
{
    "brightness", "decay", "hardness", "body", "body_q", "metallic",
    "humanize", "reverb", "space", "width", "tune", "transpose"
};

static int pd_len(const char *s) { int n = 0; while (s && s[n]) n++; return n; }

static void pd_copy(char *dst, int max, const char *src)
{
    int i = 0;
    if (max < 1) return;
    while (src && src[i] && i < max - 1) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

int pd_patch_factory_category(int program)
{
    if (program < 0 || program >= PD_PRESET_COUNT) return PD_CAT_DRUMS;
    if (program >= PD_STEEL_DRUM && program <= PD_XYLOPHONE) return PD_CAT_KEYS;
    if (program <= PD_BRUSH_KIT) return PD_CAT_DRUMS;
    return PD_CAT_PERCUSSION;
}

const char *pd_patch_category_name(int category)
{
    switch (category)
    {
    case PD_CAT_DRUMS:      return "Drum Kits";
    case PD_CAT_PERCUSSION: return "Percussion";
    case PD_CAT_KEYS:       return "Keys";
    default:                return "";
    }
}

void pd_patch_sanitize_name(char *dst, int max, const char *src, const char *fallback)
{
    int i = 0;
    if (max < 1) return;
    while (src && src[i] && i < max - 1)
    {
        unsigned char c = (unsigned char)src[i];
        if ((c < ' ' && c != '\t') || c == '|' || c == ';') c = '-';
        else if (c == '\t') c = ' ';
        dst[i] = (char)c;
        i++;
    }
    while (i > 0 && dst[i - 1] == ' ') i--;
    dst[i] = 0;
    if (i == 0 && fallback && fallback[0])
    {
        pd_patch_sanitize_name(dst, max, fallback, "User Patch");
        return;
    }
    if (i == 0) pd_copy(dst, max, "User Patch");
}

/* ---- checksum (firmware algorithm) --------------------------------------- */

static uint32_t pd_hash_u32(uint32_t h, uint32_t v)
{
    int i;
    for (i = 0; i < 4; i++) { h ^= (v >> (8 * i)) & 0xFFu; h *= 16777619u; }
    return h;
}

static uint32_t pd_hash_f32(uint32_t h, float f)
{
    union { float f; uint32_t u; } cv;
    cv.f = f;
    return pd_hash_u32(h, cv.u);
}

uint32_t pd_patch_checksum(const PDPatch *p)
{
    uint32_t h = 2166136261u;
    int i;
    if (!p) return 0;
    h = pd_hash_u32(h, p->magic);
    h = pd_hash_u32(h, p->version);
    for (i = 0; i < 16; i++) { h ^= p->uuid[i]; h *= 16777619u; }
    for (i = 0; i < PD_PATCH_NAME_MAX; i++) { h ^= (uint8_t)p->name[i]; h *= 16777619u; }
    h = pd_hash_u32(h, (uint32_t)p->program);
    for (i = 0; i < 12; i++) h = pd_hash_f32(h, p->ctrl[i]);
    h = pd_hash_f32(h, p->master);
    h = pd_hash_f32(h, p->octave);
    for (i = 0; i < PD_PATCH_SLOTS; i++)
    {
        h ^= p->slots[i].kind; h *= 16777619u;
        h = pd_hash_f32(h, p->slots[i].freq);
        h = pd_hash_f32(h, p->slots[i].p1);
        h = pd_hash_f32(h, p->slots[i].p2);
        h = pd_hash_f32(h, p->slots[i].pan);
        h = pd_hash_f32(h, p->slots[i].gain);
        h = pd_hash_u32(h, (uint32_t)p->geo[i].shape);
        h = pd_hash_u32(h, (uint32_t)p->geo[i].material);
        h = pd_hash_f32(h, p->geo[i].width);
        h = pd_hash_f32(h, p->geo[i].height);
        h = pd_hash_f32(h, p->geo[i].depth);
        h = pd_hash_f32(h, p->geo[i].wallThickness);
        h = pd_hash_f32(h, p->geo[i].tension);
        h = pd_hash_f32(h, p->geo[i].damping);
        h = pd_hash_f32(h, p->geo[i].strikePos);
        h = pd_hash_f32(h, p->geo[i].wires);
        h = pd_hash_u32(h, (uint32_t)p->cym[i].profile);
        h = pd_hash_u32(h, (uint32_t)p->cym[i].material);
        h = pd_hash_f32(h, p->cym[i].diameter);
        h = pd_hash_f32(h, p->cym[i].thickness);
        h = pd_hash_f32(h, p->cym[i].bell);
        h = pd_hash_f32(h, p->cym[i].wash);
        h = pd_hash_f32(h, p->cym[i].strike);
    }
    h = pd_hash_u32(h, (uint32_t)p->category);
    for (i = 0; i < PD_PATCH_SLOTS; i++)
    {
        int j;
        for (j = 0; j < PD_PAD_NAME_MAX; j++) { h ^= (uint8_t)p->padNames[i][j]; h *= 16777619u; }
    }
    for (i = 0; i < PD_PATCH_SLOTS; i++) h = pd_hash_f32(h, p->ens[i]);
    return h;
}

int pd_patch_seal(PDPatch *p)
{
    if (!p) return -1;
    p->magic = PD_PATCH_MAGIC;
    p->version = PD_PATCH_VERSION;
    p->checksum = pd_patch_checksum(p);
    return 0;
}

void pd_patch_make_uuid(PDPatch *p, uint32_t seed)
{
    uint32_t h = 2166136261u ^ seed * 2654435761u;
    int i;
    const char *s;
    if (!p) return;
    s = p->name;
    while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; }
    h ^= (uint32_t)p->program * 31u;
    for (i = 0; i < 12; i++) h = pd_hash_f32(h, p->ctrl[i]);
    for (i = 0; i < 16; i++)
    {
        h ^= h << 13; h ^= h >> 17; h ^= h << 5;
        p->uuid[i] = (uint8_t)(h >> ((i & 3) * 8));
    }
    p->uuid[0] = 'P';
    p->uuid[1] = 'D';
}

/* ---- range cleaning (firmware pm_clean_patch) ----------------------------- */

static float pd_clean_f(float v, float lo, float hi, float def)
{
    if (v != v) return def;                    /* NaN */
    return pd_clampf(v, lo, hi);
}

void pd_patch_clean(PDPatch *p)
{
    int i;
    if (!p) return;
    if (p->program < 0 || p->program >= PD_PRESET_COUNT) p->program = 0;
    if (p->category < 0 || p->category >= PD_CAT_COUNT)
        p->category = pd_patch_factory_category(p->program);
    for (i = 0; i < PD_PATCH_SLOTS; i++)
    {
        char *nm = p->padNames[i];
        int j, last = 0;
        for (j = 0; j < PD_PAD_NAME_MAX; j++)
        {
            unsigned char c = (unsigned char)nm[j];
            if (c == 0) break;
            if (c < ' ' || c == ':' || c == ';' || c == '|') c = (c == '\t') ? ' ' : '-';
            nm[j] = (char)c;
            if (c != ' ') last = j + 1;
        }
        if (j >= PD_PAD_NAME_MAX) nm[PD_PAD_NAME_MAX - 1] = 0;
        else nm[j] = 0;
        nm[last] = 0;
        if (last == 0) nm[0] = 0;
    }
    pd_patch_sanitize_name(p->name, PD_PATCH_NAME_MAX, p->name,
                           PD_PROGRAM_NAMES[p->program]);
    for (i = 0; i < 10; i++) p->ctrl[i] = pd_clean_f(p->ctrl[i], 0.0f, 1.0f, 0.5f);
    p->ctrl[10] = pd_clean_f(p->ctrl[10], -12.0f, 12.0f, 0.0f);
    p->ctrl[11] = pd_clean_f(p->ctrl[11], -12.0f, 12.0f, 0.0f);
    p->master = pd_clean_f(p->master, 0.0f, 1.5f, PD_FACTORY_MASTER);
    {
        float o = pd_clean_f(p->octave, -2.0f, 2.0f, 0.0f);
        p->octave = (float)((int)(o + (o >= 0.0f ? 0.5f : -0.5f)));
    }
    for (i = 0; i < PD_PATCH_SLOTS; i++)
    {
        PDStoredInstr *s = &p->slots[i];
        if (s->kind > 17) s->kind = 0;
        if (!s->kind)
        {
            s->freq = s->p1 = s->p2 = s->pan = 0.0f;
            s->gain = 1.0f;
        }
        else
        {
            s->freq = pd_clean_f(s->freq, 20.0f, 12000.0f, 440.0f);
            s->p1 = pd_clean_f(s->p1, -1000.0f, 1000.0f, 0.0f);
            s->p2 = pd_clean_f(s->p2, -1000.0f, 1000.0f, 0.0f);
            s->pan = pd_clean_f(s->pan, -1.0f, 1.0f, 0.0f);
            s->gain = pd_clean_f(s->gain, 0.05f, 2.0f, 1.0f);
        }
        if (s->kind == 16) p->geo[i] = pd_geom_clean(&p->geo[i]);
        else pd_zero(&p->geo[i], (int)sizeof p->geo[i]);
        if (s->kind == 17) p->cym[i] = pd_cym_clean(&p->cym[i]);
        else pd_zero(&p->cym[i], (int)sizeof p->cym[i]);
        p->ens[i] = s->kind ? pd_clean_f(p->ens[i], 0.0f, 1.0f, 0.0f) : 0.0f;
    }
}

void pd_patch_init_factory(PDPatch *p, int program)
{
    int i;
    if (!p) return;
    pd_zero(p, (int)sizeof *p);
    if (program < 0 || program >= PD_PRESET_COUNT) program = PD_ROCK_KIT;
    p->program = program;
    p->category = pd_patch_factory_category(program);
    pd_patch_sanitize_name(p->name, PD_PATCH_NAME_MAX, PD_PROGRAM_NAMES[program], "Factory Patch");
    for (i = 0; i < 12; i++) p->ctrl[i] = PD_DEFAULTS[program][i];
    p->master = PD_FACTORY_MASTER;
    p->octave = 0.0f;
    for (i = 0; i < PD_PATCH_SLOTS; i++) p->slots[i].gain = 1.0f;
    pd_patch_seal(p);
}

/* ---- binary .pd ------------------------------------------------------------ */

int pd_patch_write_binary(const PDPatch *p, uint8_t *buf, int buf_size)
{
    PDPatch tmp;
    if (!p || !buf || buf_size < (int)sizeof(PDPatch)) return -1;
    tmp = *p;
    pd_patch_clean(&tmp);
    pd_patch_seal(&tmp);
    memcpy(buf, &tmp, sizeof tmp);
    return (int)sizeof tmp;
}

int pd_patch_read_binary(const uint8_t *data, int len, PDPatch *out)
{
    int n;
    if (!data || !out || len < 16) return -1;
    pd_zero(out, (int)sizeof *out);
    n = len > (int)sizeof *out ? (int)sizeof *out : len;
    memcpy(out, data, (size_t)n);
    if (out->magic != PD_PATCH_MAGIC) return -1;
    if (out->version > PD_PATCH_VERSION) return -1;
    if (out->version == PD_PATCH_VERSION && n < (int)sizeof *out) return -1;
    if (out->version == PD_PATCH_VERSION && pd_patch_checksum(out) != out->checksum) return -1;
    /* Migration steps for older layouts (see patch_migration.c). */
    while (out->version < PD_PATCH_VERSION)
    {
        switch (out->version)
        {
        case 0:
            out->version = 1;
            break;
        case 1:
            out->category = pd_patch_factory_category(out->program);
            out->version = 2;
            break;
        case 2:
            pd_zero(out->padNames, (int)sizeof out->padNames);
            out->version = 3;
            break;
        case 3:
            pd_zero(out->ens, (int)sizeof out->ens);
            out->version = 4;
            break;
        default:
            return -1;
        }
    }
    pd_patch_clean(out);
    pd_patch_seal(out);
    return 0;
}

/* ---- JSON writer ----------------------------------------------------------- */

typedef struct { char *buf; int size; int len; int err; } JWrite;

static void jw_puts(JWrite *w, const char *s)
{
    if (w->err) return;
    while (*s)
    {
        if (w->len + 1 >= w->size) { w->err = 1; return; }
        w->buf[w->len++] = *s++;
    }
    w->buf[w->len] = 0;
}

static void jw_printf(JWrite *w, const char *fmt, int v)
{
    char tmp[32];
    (void)fmt;
    snprintf(tmp, sizeof tmp, "%d", v);
    jw_puts(w, tmp);
}

static void jw_num(JWrite *w, float v)
{
    char tmp[32];
    int i, n;
    if (v != v) v = 0.0f;
    snprintf(tmp, sizeof tmp, "%.6f", (double)v);
    /* trim trailing zeros */
    n = pd_len(tmp);
    if (n > 0 && strchr(tmp, '.'))
    {
        i = n - 1;
        while (i > 0 && tmp[i] == '0') tmp[i--] = 0;
        if (i > 0 && tmp[i] == '.') tmp[i] = 0;
    }
    if (strcmp(tmp, "-0") == 0) strcpy(tmp, "0");
    jw_puts(w, tmp);
}

static void jw_string(JWrite *w, const char *s)
{
    static const char hexd[] = "0123456789abcdef";
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    jw_puts(w, "\"");
    while (*p)
    {
        unsigned char c = *p++;
        char esc[8];
        switch (c)
        {
        case '"':  jw_puts(w, "\\\""); break;
        case '\\': jw_puts(w, "\\\\"); break;
        case '\n': jw_puts(w, "\\n"); break;
        case '\r': jw_puts(w, "\\r"); break;
        case '\t': jw_puts(w, "\\t"); break;
        case '\b': jw_puts(w, "\\b"); break;
        case '\f': jw_puts(w, "\\f"); break;
        default:
            if (c < 0x20)
            {
                esc[0] = '\\'; esc[1] = 'u'; esc[2] = '0'; esc[3] = '0';
                esc[4] = hexd[(c >> 4) & 15]; esc[5] = hexd[c & 15]; esc[6] = 0;
                jw_puts(w, esc);
            }
            else
            {
                char one[2];
                one[0] = (char)c; one[1] = 0;
                jw_puts(w, one);
            }
            break;
        }
    }
    jw_puts(w, "\"");
}

int pd_patch_write_json(const PDPatch *p, char *buf, int buf_size)
{
    PDPatch tmp;
    JWrite w;
    int i;
    if (!p || !buf || buf_size < 64) return -1;
    tmp = *p;
    pd_patch_clean(&tmp);
    w.buf = buf; w.size = buf_size; w.len = 0; w.err = 0;
    buf[0] = 0;

    jw_puts(&w, "{\n");
    jw_puts(&w, "  \"format\": \"" PD_JSON_FORMAT "\",\n");
    jw_puts(&w, "  \"formatVersion\": ");
    jw_printf(&w, "", PD_JSON_FORMAT_VERSION);
    jw_puts(&w, ",\n  \"name\": ");
    jw_string(&w, tmp.name);
    jw_puts(&w, ",\n  \"program\": ");
    jw_printf(&w, "", tmp.program);
    jw_puts(&w, ",\n  \"category\": ");
    jw_printf(&w, "", tmp.category);
    jw_puts(&w, ",\n  \"controls\": {");
    for (i = 0; i < 12; i++)
    {
        if (i) jw_puts(&w, ",");
        jw_puts(&w, "\n    \"");
        jw_puts(&w, PD_CTRL_NAMES[i]);
        jw_puts(&w, "\": ");
        jw_num(&w, tmp.ctrl[i]);
    }
    jw_puts(&w, "\n  },\n  \"master\": ");
    jw_num(&w, tmp.master);
    jw_puts(&w, ",\n  \"octave\": ");
    jw_num(&w, tmp.octave);
    jw_puts(&w, ",\n  \"pads\": [");
    for (i = 0; i < PD_PATCH_SLOTS; i++)
    {
        const PDStoredInstr *s = &tmp.slots[i];
        jw_puts(&w, i ? ",\n    " : "\n    ");
        jw_puts(&w, "{\"kind\": ");
        jw_printf(&w, "", s->kind);
        jw_puts(&w, ", \"freq\": "); jw_num(&w, s->freq);
        jw_puts(&w, ", \"p1\": ");   jw_num(&w, s->p1);
        jw_puts(&w, ", \"p2\": ");   jw_num(&w, s->p2);
        jw_puts(&w, ", \"pan\": ");  jw_num(&w, s->pan);
        jw_puts(&w, ", \"gain\": "); jw_num(&w, s->gain);
        jw_puts(&w, ", \"ens\": ");  jw_num(&w, tmp.ens[i]);
        jw_puts(&w, ", \"name\": ");
        jw_string(&w, tmp.padNames[i]);
        if (s->kind == 16)
        {
            const PDGeometry *g = &tmp.geo[i];
            jw_puts(&w, ", \"geo\": {\"shape\": ");
            jw_printf(&w, "", (int)g->shape);
            jw_puts(&w, ", \"material\": ");
            jw_printf(&w, "", (int)g->material);
            jw_puts(&w, ", \"w\": ");      jw_num(&w, g->width);
            jw_puts(&w, ", \"h\": ");      jw_num(&w, g->height);
            jw_puts(&w, ", \"d\": ");      jw_num(&w, g->depth);
            jw_puts(&w, ", \"wall\": ");   jw_num(&w, g->wallThickness);
            jw_puts(&w, ", \"tension\": ");jw_num(&w, g->tension);
            jw_puts(&w, ", \"damping\": ");jw_num(&w, g->damping);
            jw_puts(&w, ", \"strike\": "); jw_num(&w, g->strikePos);
            jw_puts(&w, ", \"wires\": ");  jw_num(&w, g->wires);
            jw_puts(&w, "}");
        }
        if (s->kind == 17)
        {
            const PDCymGeometry *g = &tmp.cym[i];
            jw_puts(&w, ", \"cym\": {\"profile\": ");
            jw_printf(&w, "", g->profile);
            jw_puts(&w, ", \"material\": ");
            jw_printf(&w, "", g->material);
            jw_puts(&w, ", \"diameter\": "); jw_num(&w, g->diameter);
            jw_puts(&w, ", \"thickness\": ");jw_num(&w, g->thickness);
            jw_puts(&w, ", \"bell\": ");     jw_num(&w, g->bell);
            jw_puts(&w, ", \"wash\": ");     jw_num(&w, g->wash);
            jw_puts(&w, ", \"strike\": ");   jw_num(&w, g->strike);
            jw_puts(&w, "}");
        }
        jw_puts(&w, "}");
    }
    jw_puts(&w, "\n  ]\n}\n");
    if (w.err) return -1;
    return w.len;
}

/* ---- tiny JSON DOM parser -------------------------------------------------- */

enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ };

typedef struct JVal
{
    int type;
    double num;
    char *str;                 /* J_STR value */
    char *key;                 /* key, for children of J_OBJ */
    struct JVal *child;
    struct JVal *next;
} JVal;

typedef struct { const char *p; const char *end; int nodes; } JCur;

static void jfree(JVal *v)
{
    while (v)
    {
        JVal *next = v->next;
        jfree(v->child);
        free(v->str);
        free(v->key);
        free(v);
        v = next;
    }
}

static void jskip(JCur *c)
{
    while (c->p < c->end && (*c->p == ' ' || *c->p == '\t' || *c->p == '\n' || *c->p == '\r')) c->p++;
}

static JVal *jnew(JCur *c, int type)
{
    JVal *v;
    if (++c->nodes > 4096) return NULL;
    v = (JVal *)calloc(1, sizeof *v);
    if (v) v->type = type;
    return v;
}

static void jutf8(char *out, unsigned int cp)
{
    if (cp < 0x80) { out[0] = (char)cp; out[1] = 0; }
    else if (cp < 0x800) { out[0] = (char)(0xC0 | (cp >> 6)); out[1] = (char)(0x80 | (cp & 63)); out[2] = 0; }
    else if (cp < 0x10000) { out[0] = (char)(0xE0 | (cp >> 12)); out[1] = (char)(0x80 | ((cp >> 6) & 63)); out[2] = (char)(0x80 | (cp & 63)); out[3] = 0; }
    else { out[0] = (char)(0xF0 | (cp >> 18)); out[1] = (char)(0x80 | ((cp >> 12) & 63)); out[2] = (char)(0x80 | ((cp >> 6) & 63)); out[3] = (char)(0x80 | (cp & 63)); out[4] = 0; }
}

static int jhex4(JCur *c, unsigned int *out)
{
    unsigned int v = 0;
    int i;
    if (c->end - c->p < 4) return -1;
    for (i = 0; i < 4; i++)
    {
        char ch = *c->p++;
        v <<= 4;
        if (ch >= '0' && ch <= '9') v |= (unsigned int)(ch - '0');
        else if (ch >= 'a' && ch <= 'f') v |= (unsigned int)(ch - 'a' + 10);
        else if (ch >= 'A' && ch <= 'F') v |= (unsigned int)(ch - 'A' + 10);
        else return -1;
    }
    *out = v;
    return 0;
}

/* Parses a string literal; returns malloc'd UTF-8 (no NUL guarantee issue). */
static char *jparse_string(JCur *c)
{
    size_t cap = 32, len = 0;
    char *buf;
    if (c->p >= c->end || *c->p != '"') return NULL;
    c->p++;
    buf = (char *)malloc(cap);
    if (!buf) return NULL;
    while (c->p < c->end)
    {
        char ch = *c->p++;
        char tmp[8];
        const char *add = NULL;
        int addlen = 0;
        if (ch == '"') break;
        if (ch == '\\')
        {
            if (c->p >= c->end) break;
            ch = *c->p++;
            switch (ch)
            {
            case 'n': tmp[0] = '\n'; addlen = 1; break;
            case 't': tmp[0] = '\t'; addlen = 1; break;
            case 'r': tmp[0] = '\r'; addlen = 1; break;
            case 'b': tmp[0] = '\b'; addlen = 1; break;
            case 'f': tmp[0] = '\f'; addlen = 1; break;
            case 'u':
            {
                unsigned int cp;
                if (jhex4(c, &cp) != 0) { free(buf); return NULL; }
                if (cp >= 0xD800 && cp <= 0xDBFF && c->end - c->p >= 6 &&
                    c->p[0] == '\\' && c->p[1] == 'u')
                {
                    const char *save = c->p;
                    unsigned int lo;
                    c->p += 2;
                    if (jhex4(c, &lo) == 0 && lo >= 0xDC00 && lo <= 0xDFFF)
                        cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                    else
                        c->p = save;
                }
                jutf8(tmp, cp);
                addlen = pd_len(tmp);
                break;
            }
            default: tmp[0] = ch; addlen = 1; break;
            }
            add = tmp;
        }
        else
        {
            tmp[0] = ch; tmp[1] = 0;
            add = tmp; addlen = 1;
        }
        if (len + (size_t)addlen + 1 > cap)
        {
            char *nb;
            while (len + (size_t)addlen + 1 > cap) cap *= 2;
            nb = (char *)realloc(buf, cap);
            if (!nb) { free(buf); return NULL; }
            buf = nb;
        }
        memcpy(buf + len, add, (size_t)addlen);
        len += (size_t)addlen;
    }
    buf[len] = 0;
    return buf;
}

static JVal *jparse_value(JCur *c, int depth);

static int jexpect(JCur *c, const char *word)
{
    size_t n = strlen(word);
    if ((size_t)(c->end - c->p) < n || memcmp(c->p, word, n) != 0) return -1;
    c->p += n;
    return 0;
}

static JVal *jparse_value(JCur *c, int depth)
{
    JVal *v;
    char ch;
    if (depth > 16) return NULL;
    jskip(c);
    if (c->p >= c->end) return NULL;
    ch = *c->p;
    if (ch == '{')
    {
        JVal **tail = &v;
        v = jnew(c, J_OBJ);
        if (!v) return NULL;
        tail = &v->child;
        c->p++;
        jskip(c);
        if (c->p < c->end && *c->p == '}') { c->p++; return v; }
        for (;;)
        {
            char *key;
            jskip(c);
            key = jparse_string(c);
            JVal *child;
            if (!key) { jfree(v); return NULL; }
            jskip(c);
            if (c->p >= c->end || *c->p != ':') { free(key); jfree(v); return NULL; }
            c->p++;
            child = jparse_value(c, depth + 1);
            if (!child) { free(key); jfree(v); return NULL; }
            child->key = key;
            *tail = child;
            tail = &child->next;
            jskip(c);
            if (c->p < c->end && *c->p == ',') { c->p++; continue; }
            if (c->p < c->end && *c->p == '}') { c->p++; break; }
            jfree(v);
            return NULL;
        }
        return v;
    }
    if (ch == '[')
    {
        JVal **tail;
        v = jnew(c, J_ARR);
        if (!v) return NULL;
        tail = &v->child;
        c->p++;
        jskip(c);
        if (c->p < c->end && *c->p == ']') { c->p++; return v; }
        for (;;)
        {
            JVal *child = jparse_value(c, depth + 1);
            if (!child) { jfree(v); return NULL; }
            *tail = child;
            tail = &child->next;
            jskip(c);
            if (c->p < c->end && *c->p == ',') { c->p++; continue; }
            if (c->p < c->end && *c->p == ']') { c->p++; break; }
            jfree(v);
            return NULL;
        }
        return v;
    }
    if (ch == '"')
    {
        char *s = jparse_string(c);
        if (!s) return NULL;
        v = jnew(c, J_STR);
        if (!v) { free(s); return NULL; }
        v->str = s;
        return v;
    }
    if (ch == 't') { if (jexpect(c, "true") != 0) return NULL; v = jnew(c, J_BOOL); if (v) v->num = 1; return v; }
    if (ch == 'f') { if (jexpect(c, "false") != 0) return NULL; v = jnew(c, J_BOOL); if (v) v->num = 0; return v; }
    if (ch == 'n') { if (jexpect(c, "null") != 0) return NULL; return jnew(c, J_NULL); }
    /* number */
    {
        char tmp[64];
        int n = 0;
        const char *start = c->p;
        while (c->p < c->end)
        {
            char d = *c->p;
            if ((d >= '0' && d <= '9') || d == '-' || d == '+' || d == '.' || d == 'e' || d == 'E') c->p++;
            else break;
        }
        if (c->p == start || c->p - start >= (ptrdiff_t)sizeof tmp) return NULL;
        memcpy(tmp, start, (size_t)(c->p - start));
        tmp[c->p - start] = 0;
        (void)n;
        v = jnew(c, J_NUM);
        if (v) v->num = strtod(tmp, NULL);
        return v;
    }
}

static const JVal *jget(const JVal *obj, const char *key)
{
    const JVal *ch;
    if (!obj || obj->type != J_OBJ) return NULL;
    for (ch = obj->child; ch; ch = ch->next)
        if (ch->key && strcmp(ch->key, key) == 0) return ch;
    return NULL;
}

static const JVal *jget2(const JVal *obj, const char *k1, const char *k2)
{
    const JVal *v = jget(obj, k1);
    if (!v && k2) v = jget(obj, k2);
    return v;
}

static int jnum(const JVal *v, double def, double *out)
{
    if (!v) return 0;
    if (v->type == J_NUM) { *out = v->num; return 1; }
    if (v->type == J_BOOL) { *out = v->num; return 1; }
    (void)def;
    return 0;
}

static int jnum2(const JVal *obj, const char *k1, const char *k2, double *out)
{
    return jnum(jget2(obj, k1, k2), 0, out);
}

static int jstr2(const JVal *obj, const char *k1, const char *k2, const char **out)
{
    const JVal *v = jget2(obj, k1, k2);
    if (!v || v->type != J_STR) return 0;
    *out = v->str;
    return 1;
}

static int pd_program_from_name(const char *name)
{
    int i;
    if (!name) return -1;
    for (i = 0; i < PD_PRESET_COUNT; i++)
        if (strcmp(name, PD_PROGRAM_NAMES[i]) == 0) return i;
    return -1;
}

int pd_patch_read_json(const char *text, int len, PDPatch *out)
{
    JCur cur;
    JVal *root;
    PDPatch tmp;
    const JVal *pads, *p;
    const JVal *source;
    double d;
    int i, program;
    const char *s;

    if (!text || !out || len <= 0 || len > 1024 * 1024) return -1;
    cur.p = text; cur.end = text + len; cur.nodes = 0;
    root = jparse_value(&cur, 0);
    if (!root || root->type != J_OBJ) { jfree(root); return -1; }

    /* program: programId, then program (number or preset name) */
    program = 0;
    if (jnum2(root, "programId", NULL, &d)) program = (int)(d + (d >= 0 ? 0.5 : -0.5));
    else if (jnum2(root, "program", NULL, &d)) program = (int)(d + (d >= 0 ? 0.5 : -0.5));
    else if (jstr2(root, "program", NULL, &s))
    {
        int pi = pd_program_from_name(s);
        if (pi >= 0) program = pi;
    }
    if (program < 0 || program >= PD_PRESET_COUNT) program = 0;
    pd_patch_init_factory(&tmp, program);

    if (jstr2(root, "name", NULL, &s)) pd_copy(tmp.name, PD_PATCH_NAME_MAX, s);
    if (jnum2(root, "category", NULL, &d)) tmp.category = (int)d;
    if (jstr2(root, "uuid", NULL, &s) && pd_len(s) == 32)
    {
        int ok = 1, k;
        for (k = 0; k < 16 && ok; k++)
        {
            int hi = -1, lo = -1, j;
            for (j = 0; j < 2; j++)
            {
                char ch = s[k * 2 + j];
                int v = (ch >= '0' && ch <= '9') ? ch - '0'
                      : (ch >= 'a' && ch <= 'f') ? ch - 'a' + 10
                      : (ch >= 'A' && ch <= 'F') ? ch - 'A' + 10 : -1;
                if (v < 0) { ok = 0; break; }
                if (j == 0) hi = v; else lo = v;
            }
            if (ok) tmp.uuid[k] = (uint8_t)((hi << 4) | lo);
        }
        if (!ok) pd_zero(tmp.uuid, 16);
    }

    /* controls live under "controls" in our files, at the top level in
       loose files the firmware Editor tolerates. */
    source = jget(root, "controls");
    if (!source || source->type != J_OBJ) source = root;
    for (i = 0; i < 12; i++)
        if (jnum2(source, PD_CTRL_NAMES[i], NULL, &d)) tmp.ctrl[i] = (float)d;
    if (!jget2(source, "tune", NULL) && jnum2(root, "pitch", NULL, &d) && d >= -12 && d <= 12)
        tmp.ctrl[10] = (float)d;
    if (jnum2(source, "master", NULL, &d)) tmp.master = (float)d;
    else if (jnum2(root, "master", NULL, &d)) tmp.master = (float)d;
    if (jnum2(source, "octave", NULL, &d)) tmp.octave = (float)d;
    else if (jnum2(root, "octave", NULL, &d)) tmp.octave = (float)d;

    pads = jget(root, "pads");
    if (pads && pads->type == J_ARR)
    {
        int idx = 0;
        for (p = pads->child; p && idx < PD_PATCH_SLOTS; p = p->next, idx++)
        {
            PDStoredInstr *si;
            const JVal *geo, *cym;
            if (p->type != J_OBJ) continue;
            si = &tmp.slots[idx];
            if (jnum2(p, "kind", "kindId", &d)) si->kind = (uint8_t)(d + (d >= 0 ? 0.5 : -0.5));
            if (jnum2(p, "freq", NULL, &d)) si->freq = (float)d;
            if (jnum2(p, "p1", NULL, &d)) si->p1 = (float)d;
            if (jnum2(p, "p2", NULL, &d)) si->p2 = (float)d;
            if (jnum2(p, "pan", NULL, &d)) si->pan = (float)d;
            if (jnum2(p, "gain", "level", &d)) si->gain = (float)d;
            if (jnum2(p, "ens", "ensemble", &d)) tmp.ens[idx] = (float)d;
            if (jstr2(p, "name", NULL, &s)) pd_copy(tmp.padNames[idx], PD_PAD_NAME_MAX, s);
            geo = jget2(p, "geo", "geometry");
            if (geo && geo->type == J_OBJ)
            {
                PDGeometry *g = &tmp.geo[idx];
                if (jnum2(geo, "shape", NULL, &d)) g->shape = (PDShape)(int)d;
                if (jnum2(geo, "material", NULL, &d)) g->material = (PDMaterial)(int)d;
                if (jnum2(geo, "w", "width", &d)) g->width = (float)d;
                if (jnum2(geo, "h", "height", &d)) g->height = (float)d;
                if (jnum2(geo, "d", "depth", &d)) g->depth = (float)d;
                if (jnum2(geo, "wall", "wallThickness", &d)) g->wallThickness = (float)d;
                if (jnum2(geo, "tension", NULL, &d)) g->tension = (float)d;
                if (jnum2(geo, "damping", NULL, &d)) g->damping = (float)d;
                if (jnum2(geo, "strike", "strikePos", &d)) g->strikePos = (float)d;
                if (jnum2(geo, "wires", NULL, &d)) g->wires = (float)d;
            }
            cym = jget2(p, "cym", "cymbals");
            if (!cym) cym = jget(p, "cymg");
            if (cym && cym->type == J_OBJ)
            {
                PDCymGeometry *g = &tmp.cym[idx];
                if (jnum2(cym, "profile", "profileId", &d)) g->profile = (int)d;
                if (jnum2(cym, "material", "materialId", &d)) g->material = (int)d;
                if (jnum2(cym, "diameter", NULL, &d)) g->diameter = (float)d;
                if (jnum2(cym, "thickness", NULL, &d)) g->thickness = (float)d;
                if (jnum2(cym, "bell", NULL, &d)) g->bell = (float)d;
                if (jnum2(cym, "wash", NULL, &d)) g->wash = (float)d;
                if (jnum2(cym, "strike", NULL, &d)) g->strike = (float)d;
            }
        }
    }

    jfree(root);
    pd_patch_clean(&tmp);
    pd_patch_seal(&tmp);
    *out = tmp;
    return 0;
}

/* ---- sniffing and files ------------------------------------------------------ */

int pd_patch_is_json(const uint8_t *data, int len)
{
    int i = 0;
    if (!data || len < 1) return -1;
    while (i < len && (data[i] == ' ' || data[i] == '\t' || data[i] == '\r' || data[i] == '\n')) i++;
    if (i < len && data[i] == '{') return 1;
    if (len >= 4 && data[0] == 0x44 && data[1] == 0x50 && data[2] == 0x44 && data[3] == 0x50) return 0;
    return -1;
}

int pd_patch_read_any(const uint8_t *data, int len, PDPatch *out)
{
    int is_json = pd_patch_is_json(data, len);
    if (is_json < 0) return -1;
    if (is_json) return pd_patch_read_json((const char *)data, len, out);
    return pd_patch_read_binary(data, len, out);
}

static uint8_t *pd_read_all(const char *path, int *len_out)
{
    FILE *f = fopen(path, "rb");
    uint8_t *buf;
    long size;
    size_t got;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    size = ftell(f);
    if (size < 0 || size > 16 * 1024 * 1024) { fclose(f); return NULL; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    buf = (uint8_t *)malloc(size > 0 ? (size_t)size : 1);
    if (!buf) { fclose(f); return NULL; }
    got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) { free(buf); return NULL; }
    *len_out = (int)size;
    return buf;
}

int pd_patch_read_file(const char *path, PDPatch *out)
{
    uint8_t *data;
    int len = 0, rc;
    if (!path || !out) return -1;
    data = pd_read_all(path, &len);
    if (!data) return -1;
    rc = pd_patch_read_any(data, len, out);
    free(data);
    return rc;
}

int pd_patch_file_is_json(const char *path)
{
    uint8_t *data;
    int len = 0, rc;
    if (!path) return -1;
    data = pd_read_all(path, &len);
    if (!data) return -1;
    rc = pd_patch_is_json(data, len);
    free(data);
    return rc;
}

int pd_patch_write_file(const char *path, const PDPatch *p, int json)
{
    FILE *f;
    int ok = -1;
    if (!path || !p) return -1;
    f = fopen(path, "wb");
    if (!f) return -1;
    if (json)
    {
        char *buf = (char *)malloc(65536);
        if (buf)
        {
            int n = pd_patch_write_json(p, buf, 65536);
            if (n > 0 && fwrite(buf, 1, (size_t)n, f) == (size_t)n) ok = 0;
            free(buf);
        }
    }
    else
    {
        uint8_t buf[PDPATCH_BINARY_SIZE];
        int n = pd_patch_write_binary(p, buf, (int)sizeof buf);
        if (n > 0 && fwrite(buf, 1, (size_t)n, f) == (size_t)n) ok = 0;
    }
    if (fclose(f) != 0) ok = -1;
    return ok;
}
