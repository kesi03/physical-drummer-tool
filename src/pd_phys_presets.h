#ifndef PD_PHYS_PRESETS_H
#define PD_PHYS_PRESETS_H

/*
 * pd_phys_presets.h - Physical Designer browser presets.
 * Transcribed from the firmware editor (editor/index.html:
 * DRUM_ITEMS / METAL_ITEMS / CYM_ITEMS / PERC_ITEMS / GEO_PRESETS),
 * so the plugin's Physical Designer lists the same instruments.
 */

#include "dsp/pd_geometry.h"

typedef struct
{
    const char *name;
    float pan;
    PDGeometry geo;
    const char *desc;
} PdPhysGeoItem;

#define PG(shape_, material_, w_, h_, d_, wall_, tension_, damping_, strike_, wires_) \
    { shape_, material_, w_, h_, d_, wall_, tension_, damping_, strike_, wires_ }

static const PdPhysGeoItem PD_DRUM_ITEMS[] =
{
    { "Kick Drum", 0, PG(SHAPE_CYLINDER, MATERIAL_MAPLE, 56, 46, 56, 10, .11f, .70f, .5f, 0),
      "A large, slack cylinder. The big air volume gives a deep fundamental and a long shell resonance; high damping keeps the front head under control." },
    { "Snare Drum", .05f, PG(SHAPE_CYLINDER, MATERIAL_BIRCH, 35, 13, 35, 6, .32f, .30f, .5f, .75f),
      "A shallow birch shell with snare wires. Head tension tunes the drum, the wires add a sympathetic buzz, and the shell colours the body." },
    { "Deep Snare", .05f, PG(SHAPE_CYLINDER, MATERIAL_MAHOGANY, 35, 20, 35, 8, .30f, .42f, .5f, .55f),
      "A deeper mahogany shell: lower and warmer than a standard snare, with a looser wire response." },
    { "Rack Tom", -.2f, PG(SHAPE_CYLINDER, MATERIAL_MAPLE, 30, 30, 30, 7, .42f, .40f, .5f, 0),
      "A medium maple tom. Tension sets the pitch, damping shortens the ring, and the shell adds a rounded body." },
    { "Floor Tom", .3f, PG(SHAPE_CYLINDER, MATERIAL_MAPLE, 40, 40, 40, 8, .28f, .45f, .5f, 0),
      "A big, loose floor tom. The wide head and deep shell push the fundamental down and let it ring." },
    { "Timbale", .35f, PG(SHAPE_CYLINDER, MATERIAL_BRASS, 16, 14, 16, 2, .95f, .35f, .5f, 0),
      "A small brass-shell timbale: very tight heads and a thin shell give a cutting, bright crack." },
    { "Conga", .15f, PG(SHAPE_CYLINDER, MATERIAL_MAHOGANY, 25.4f, 60, 25.4f, 8, .744f, .50f, .5f, 0),
      "A tall mahogany conga. The long shell supports the open tone; strike closer to the edge for more slap." },
    { "Bongo", -.35f, PG(SHAPE_CYLINDER, MATERIAL_MAHOGANY, 19, 20, 19, 5, .85f, .55f, .5f, 0),
      "A small, tightly tuned bongo. Short shell, high head tension, quick decay." },
    { "Djembe", -.05f, PG(SHAPE_CYLINDER, MATERIAL_MAHOGANY, 33, 60, 33, 12, .86f, .45f, .5f, 0),
      "A goblet-shaped hand drum with a very tight head: bright slaps over a deep, resonant body." },
    { "Cajon", 0, PG(SHAPE_BOX, MATERIAL_OAK, 30, 48, 30, 12, .19f, .50f, .5f, .15f),
      "A wooden box played as a drum. The thin front panel is the head; the internal wires add the snare-like buzz." },
    { "Frame Drum", .05f, PG(SHAPE_CYLINDER, MATERIAL_BIRCH, 40, 8, 40, 5, .55f, .55f, .5f, 0),
      "A wide, shallow frame drum. The broad head is lower and rounder than a tom, with a soft, airy attack." },
};
#define PD_DRUM_ITEM_COUNT ((int)(sizeof PD_DRUM_ITEMS / sizeof PD_DRUM_ITEMS[0]))

static const PdPhysGeoItem PD_METAL_ITEMS[] =
{
    { "Cowbell", .15f, PG(SHAPE_BOX, MATERIAL_STEEL, 12, 10, 12, 3, .80f, .10f, .5f, 0),
      "A welded steel box: two stiff plates make a short, bright clank. Bigger boxes drop the pitch." },
    { "Triangle", .5f, PG(SHAPE_BAR, MATERIAL_STEEL, 20, 1, 20, 1, .90f, .05f, .5f, 0),
      "A thin steel bar bent into a triangle. Very low damping and a high bar mode leave a long, pure ring." },
    { "Agogo", .3f, PG(SHAPE_BELL, MATERIAL_BRASS, 10, 8, 10, 2, .90f, .10f, .5f, 0),
      "A small brass bell. The short, stiff bell shape gives a bright, pitched clank that cuts through the kit." },
    { "Steel Drum", 0, PG(SHAPE_BELL, MATERIAL_STEEL, 30, 20, 30, 2, .70f, .20f, .5f, 0),
      "A hammered steel pan. The tuned notes around the bowl behave like stiff bells: warm fundamental, bright harmonics." },
    { "Handpan", 0, PG(SHAPE_BELL, MATERIAL_STEEL, 55, 25, 55, 2, .35f, .25f, .5f, 0),
      "A large nitrided-steel shell. Low tension and a big bell give a soft, long, singing tone." },
    { "Glockenspiel", .4f, PG(SHAPE_BAR, MATERIAL_ALUMINIUM, 20, 1, 20, 1, .60f, .05f, .5f, 0),
      "A short aluminium bar. Stiff and light, it rings high and clean with very little body." },
    { "Marimba", -.1f, PG(SHAPE_BAR, MATERIAL_OAK, 40, 3, 20, 1, .50f, .15f, .5f, 0),
      "A wooden bar with a tuned resonator. The soft material damps the highs, leaving a warm, woody fundamental." },
    { "Vibraphone", .2f, PG(SHAPE_BAR, MATERIAL_ALUMINIUM, 45, 4, 20, 1, .50f, .10f, .5f, 0),
      "An aluminium bar with a long ring. The metal bar keeps the upper modes alive for a shimmering sustain." },
    { "Bell", .1f, PG(SHAPE_BELL, MATERIAL_BRASS, 20, 20, 20, 2, .80f, .05f, .5f, 0),
      "A classic brass bell. The bell shape stretches the modes into inharmonic partials and rings for a long time." },
    { "Crotale", .55f, PG(SHAPE_BELL, MATERIAL_STEEL, 12, 12, 12, 1, .90f, .03f, .5f, 0),
      "A tiny, very stiff steel bell: extremely bright, with a long, pure upper ring." },
    { "Slit Drum", 0, PG(SHAPE_BOX, MATERIAL_OAK, 40, 20, 25, 6, .30f, .40f, .5f, 0),
      "A hollow wooden log with tuned slits. The box modes are short and woody, with a dry knock." },
};
#define PD_METAL_ITEM_COUNT ((int)(sizeof PD_METAL_ITEMS / sizeof PD_METAL_ITEMS[0]))

typedef struct
{
    const char *name;
    float pan;
    PDCymGeometry cym;
    const char *desc;
} PdPhysCymItem;

#define PC(profile_, material_, diameter_, thickness_, bell_, wash_, strike_) \
    { profile_, material_, diameter_, thickness_, bell_, wash_, strike_ }

static const PdPhysCymItem PD_CYM_ITEMS[] =
{
    { "Hi-Hat Closed", .35f, PC(CYMBAL_PROFILE_HIHAT_CLOSED, CYM_MAT_B20, 35, 1.1f, .30f, .35f, .20f),
      "Two B20 plates pressed together. The metal is heavily damped, leaving a short, tight chick." },
    { "Hi-Hat Open", .35f, PC(CYMBAL_PROFILE_HIHAT_OPEN, CYM_MAT_B20, 35, 1.1f, .30f, .70f, .30f),
      "The same plates held apart. Wash builds between them and dies away over a second or two." },
    { "Crash", -.3f, PC(CYMBAL_PROFILE_CRASH, CYM_MAT_B20, 42, 1.2f, .50f, .60f, .50f),
      "A medium B20 crash. Large diameter and thin gauge give a wide, lingering wash; the bell adds a little ping." },
    { "Thin Crash", -.25f, PC(CYMBAL_PROFILE_CRASH, CYM_MAT_B8, 45, 1.0f, .50f, .85f, .60f),
      "A thin B8 crash: faster to open, wider and trashier, with a shorter stick attack." },
    { "Ride", .5f, PC(CYMBAL_PROFILE_RIDE, CYM_MAT_B20, 50, 1.5f, .70f, .35f, .30f),
      "A heavy B20 ride. The thick plate stays controlled; the large bell gives a clear, defined ping." },
    { "Dry Ride", .5f, PC(CYMBAL_PROFILE_RIDE, CYM_MAT_B8, 50, 1.7f, .65f, .20f, .25f),
      "A thick, dry ride with very little wash: mostly stick definition and a compact bell." },
    { "Splash", -.35f, PC(CYMBAL_PROFILE_SPLASH, CYM_MAT_B20, 25, .8f, .50f, .80f, .50f),
      "A tiny, thin splash. It opens instantly into a bright, short wash and decays quickly." },
    { "China", .6f, PC(CYMBAL_PROFILE_CHINA, CYM_MAT_B20, 45, 1.2f, .40f, .70f, .50f),
      "A reversed-profile China. The bent edge and trashy alloy give a dark, explosive wash." },
};
#define PD_CYM_ITEM_COUNT ((int)(sizeof PD_CYM_ITEMS / sizeof PD_CYM_ITEMS[0]))

/* Percussion models (percLow mapping in the firmware editor). */
enum
{
    PD_PERC_SHAKER, PD_PERC_CABASA, PD_PERC_MARACAS, PD_PERC_GUIRO, PD_PERC_CUICA,
    PD_PERC_WHISTLE, PD_PERC_CLAVES, PD_PERC_WOODBLOCK, PD_PERC_CLAP, PD_PERC_SLITDRUM,
    PD_PERC_COUNT
};

typedef struct
{
    const char *name;
    int model;               /* PD_PERC_* */
    float pan, size, damping, strike;
    int material;            /* 0 gourd, 1 wood, 2 metal, 3 clay */
    const char *desc;
} PdPhysPercItem;

static const PdPhysPercItem PD_PERC_ITEMS[] =
{
    { "Shaker", PD_PERC_SHAKER, .4f, 10, .5f, .6f, 0,
      "A closed gourd filled with beads. Size sets the brightness, damping the tail, and strike how hard the beads hit." },
    { "Cabasa", PD_PERC_CABASA, .45f, 8, .4f, .6f, 2,
      "A metal-bead cabasa: dense, high-frequency bead noise with a short, scratchy decay." },
    { "Maracas", PD_PERC_MARACAS, -.4f, 12, .5f, .6f, 0,
      "A pair of gourd maracas. The larger the gourd, the lower and softer the bead noise." },
    { "Guiro", PD_PERC_GUIRO, .3f, 30, .4f, .6f, 0,
      "A notched gourd scraped with a stick. Size and damping change the tick spacing and the scrape length." },
    { "Cuica", PD_PERC_CUICA, .2f, 30, .4f, .7f, 1,
      "A friction drum: a stick through the skin is rubbed to make the skin glide up in pitch. Damping shortens the slide." },
    { "Samba Whistle", PD_PERC_WHISTLE, 0, 20, .3f, .6f, 1,
      "A wooden samba whistle. Its pitch is set by the chamber size; damping controls how long the tone holds." },
    { "Claves", PD_PERC_CLAVES, 0, 20, .3f, .6f, 1,
      "Two hardwood sticks. A clean, dry, pitched click with almost no body." },
    { "Wood Block (high)", PD_PERC_WOODBLOCK, -.1f, 15, .4f, .6f, 1,
      "A small hollow wood block with a tight, high knock and a short decay." },
    { "Wood Block (low)", PD_PERC_WOODBLOCK, .1f, 22, .45f, .6f, 1,
      "A larger wood block: lower in pitch and a little rounder than the high block." },
    { "Hand Clap", PD_PERC_CLAP, 0, 20, .5f, .6f, 0,
      "A wide band of hand noise built from three quick bursts and a short tail." },
    { "Slit Drum", PD_PERC_SLITDRUM, 0, 40, .4f, .6f, 1,
      "A hollow log with tuned slits. The body is woody and dry; larger logs drop the pitch." },
};
#define PD_PERC_ITEM_COUNT ((int)(sizeof PD_PERC_ITEMS / sizeof PD_PERC_ITEMS[0]))

/* Geometry starting points: [name, shape, material, w, h, d, wall, tension, damping, strike] */
typedef struct { const char *name; PDGeometry geo; } PdGeoPreset;

static const PdGeoPreset PD_GEO_PRESETS[] =
{
    { "Tumba (low conga)", PG(SHAPE_CYLINDER, MATERIAL_MAPLE, 28, 75, 28, 8, .62f, .45f, .5f, 0) },
    { "Conga", PG(SHAPE_CYLINDER, MATERIAL_MAPLE, 25.4f, 60, 25.4f, 8, .744f, .5f, .5f, 0) },
    { "Quinto (high conga)", PG(SHAPE_CYLINDER, MATERIAL_MAPLE, 20, 50, 20, 8, .81f, .5f, .5f, 0) },
    { "Bongo, large", PG(SHAPE_CYLINDER, MATERIAL_MAPLE, 19, 20, 19, 5, .85f, .55f, .5f, 0) },
    { "Bongo, small", PG(SHAPE_CYLINDER, MATERIAL_MAPLE, 17, 17, 17, 5, .89f, .55f, .5f, 0) },
    { "Timbale", PG(SHAPE_CYLINDER, MATERIAL_BRASS, 16, 14, 16, 2, .95f, .35f, .5f, 0) },
    { "Snare, 14 inch", PG(SHAPE_CYLINDER, MATERIAL_BIRCH, 35, 13, 35, 6, .32f, .3f, .5f, 0) },
    { "Tom, 12 inch", PG(SHAPE_CYLINDER, MATERIAL_MAPLE, 30, 30, 30, 7, .42f, .4f, .5f, 0) },
    { "Floor tom, 16 inch", PG(SHAPE_CYLINDER, MATERIAL_MAPLE, 40, 40, 40, 8, .28f, .4f, .5f, 0) },
    { "Kick, 22 inch", PG(SHAPE_CYLINDER, MATERIAL_MAPLE, 56, 46, 56, 10, .11f, .7f, .5f, 0) },
    { "Cajon", PG(SHAPE_BOX, MATERIAL_OAK, 30, 48, 30, 12, .19f, .5f, .5f, 0) },
    { "Djembe", PG(SHAPE_CYLINDER, MATERIAL_MAHOGANY, 33, 60, 33, 12, .86f, .45f, .5f, 0) },
    { "Steel bell", PG(SHAPE_BELL, MATERIAL_STEEL, 12, 10, 12, 3, .8f, .1f, .5f, 0) },
};
#define PD_GEO_PRESET_COUNT ((int)(sizeof PD_GEO_PRESETS / sizeof PD_GEO_PRESETS[0]))

/* percLow(): percussion preset parameters -> low-level pad design fields.
   Port of percLow() in the firmware editor. */
static inline void pd_perc_low(int model, float size, float damping, float strike,
                               int material, int *kind, float *freq, float *p1, float *p2)
{
    static const float mat_f[4] = { 1.00f, 1.10f, 1.25f, 1.05f };
    float matF = (material >= 0 && material < 4) ? mat_f[material] : 1.0f;
    float sz = size < 2 ? 2 : (size > 80 ? 80 : size);
    float damp = damping, strk = strike;
    (void)strk;
    *kind = 8; *freq = 1400.0f; *p1 = 0.08f; *p2 = 0.2f;
    switch (model)
    {
    case PD_PERC_SHAKER:
        *kind = 10;
        *freq = 65000.0f / sz * matF; if (*freq < 1500) *freq = 1500; if (*freq > 13000) *freq = 13000;
        *p1 = .05f + .40f * (1 - damp); if (*p1 < .05f) *p1 = .05f; if (*p1 > .9f) *p1 = .9f;
        *p2 = .4f + 1.4f * strike * (1 - .4f * damp); if (*p2 < .1f) *p2 = .1f; if (*p2 > 2) *p2 = 2;
        break;
    case PD_PERC_CABASA:
        *kind = 10;
        *freq = 82000.0f / sz * matF; if (*freq < 2000) *freq = 2000; if (*freq > 14000) *freq = 14000;
        *p1 = .04f + .25f * (1 - damp); if (*p1 < .04f) *p1 = .04f; if (*p1 > .6f) *p1 = .6f;
        *p2 = .6f + 1.2f * strike; if (*p2 < .1f) *p2 = .1f; if (*p2 > 2) *p2 = 2;
        break;
    case PD_PERC_MARACAS:
        *kind = 10;
        *freq = 58000.0f / sz * matF; if (*freq < 1200) *freq = 1200; if (*freq > 12000) *freq = 12000;
        *p1 = .06f + .35f * (1 - damp); if (*p1 < .05f) *p1 = .05f; if (*p1 > .8f) *p1 = .8f;
        *p2 = .5f + 1.2f * strike; if (*p2 < .1f) *p2 = .1f; if (*p2 > 2) *p2 = 2;
        break;
    case PD_PERC_GUIRO:
    {
        float ticks;
        *kind = 13;
        *freq = 70000.0f / sz * matF; if (*freq < 1800) *freq = 1800; if (*freq > 9000) *freq = 9000;
        ticks = 4.0f + 16.0f * (sz / 40.0f); if (ticks < 2) ticks = 2; if (ticks > 24) ticks = 24;
        *p1 = (float)(int)(ticks + 0.5f);
        *p2 = .032f - .018f * (1 - damp); if (*p2 < .008f) *p2 = .008f; if (*p2 > .04f) *p2 = .04f;
        break;
    }
    case PD_PERC_CUICA:
    {
        float r = 320.0f;
        int i;
        for (i = 0; i < 20; i++) r = 0.5f * (r + (320.0f * 320.0f * 30.0f / sz) / r);
        *kind = 15;
        *freq = r; if (*freq < 180) *freq = 180; if (*freq > 700) *freq = 700;
        *p1 = .2f + .8f * (1 - damp); if (*p1 < .1f) *p1 = .1f; if (*p1 > 1) *p1 = 1;
        *p2 = strike > .5f ? 1.0f : 0.0f;
        break;
    }
    case PD_PERC_WHISTLE:
    {
        float r = 2700.0f;
        int i;
        for (i = 0; i < 20; i++) r = 0.5f * (r + (2700.0f * 2700.0f * 20.0f / sz) / r);
        *kind = 14;
        *freq = r; if (*freq < 1200) *freq = 1200; if (*freq > 4500) *freq = 4500;
        *p1 = .08f + .92f * (1 - damp); if (*p1 < .05f) *p1 = .05f; if (*p1 > 1) *p1 = 1;
        *p2 = 0;
        break;
    }
    case PD_PERC_CLAVES:
    {
        float r = 1600.0f;
        int i;
        for (i = 0; i < 20; i++) r = 0.5f * (r + (1600.0f * 1600.0f * 20.0f / sz) / r);
        *kind = 8;
        *freq = r; if (*freq < 300) *freq = 300; if (*freq > 4500) *freq = 4500;
        *p1 = .05f + .25f * (1 - damp); if (*p1 < .03f) *p1 = .03f; if (*p1 > .5f) *p1 = .5f;
        *p2 = .1f + .7f * strike; if (*p2 < 0) *p2 = 0; if (*p2 > 1) *p2 = 1;
        break;
    }
    case PD_PERC_WOODBLOCK:
    {
        float r = 1000.0f;
        int i;
        for (i = 0; i < 20; i++) r = 0.5f * (r + (1000.0f * 1000.0f * 20.0f / sz) / r);
        *kind = 8;
        *freq = r; if (*freq < 200) *freq = 200; if (*freq > 4000) *freq = 4000;
        *p1 = .04f + .20f * (1 - damp); if (*p1 < .03f) *p1 = .03f; if (*p1 > .4f) *p1 = .4f;
        *p2 = .1f + .5f * strike; if (*p2 < 0) *p2 = 0; if (*p2 > 1) *p2 = 1;
        break;
    }
    case PD_PERC_CLAP:
        *kind = 3; *freq = 0; *p1 = 0; *p2 = 0;
        break;
    case PD_PERC_SLITDRUM:
    {
        float r = 1600.0f, target = 1600.0f * 1600.0f * 30.0f / sz;
        int i;
        for (i = 0; i < 20; i++) r = 0.5f * (r + target / r);
        *kind = 9;
        *freq = r; if (*freq < 90) *freq = 90; if (*freq > 2500) *freq = 2500;
        *p1 = 11;
        *p2 = 2.2f * (1 - damp); if (*p2 < .2f) *p2 = .2f; if (*p2 > 3) *p2 = 3;
        break;
    }
    default:
        break;
    }
}

#endif
