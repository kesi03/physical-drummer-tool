#include <string.h>

#include "pd_params.h"
#include "dsp/pd_math.h"

/* Mirrors PARAMS[] in the firmware's main.c. Do not reorder. */
static const PdParamDef PD_PARAM_DEFS[PD_PAR_COUNT] =
{
    { "program",    "Preset",     0.0f, 16.0f, 0.0f, "",    1 },
    { "master",     "Master",     0.0f, 1.5f, 0.90f, "",    0 },
    { "brightness", "Brightness", 0.0f, 1.0f, 0.5f, "",     0 },
    { "decay",      "Decay",      0.0f, 1.0f, 0.5f, "",     0 },
    { "hardness",   "Hardness",   0.0f, 1.0f, 0.5f, "",     0 },
    { "metallic",   "Metallic",   0.0f, 1.0f, 0.5f, "",     0 },
    { "body",       "Body",       0.0f, 1.0f, 0.5f, "",     0 },
    { "body_q",     "Body Q",     0.0f, 1.0f, 0.5f, "",     0 },
    { "humanize",   "Humanize",   0.0f, 1.0f, 0.2f, "",     0 },
    { "tune",       "Tune",      -12.0f, 12.0f, 0.0f, "st", 0 },
    { "reverb",     "Reverb",     0.0f, 1.0f, 0.2f, "",     0 },
    { "space",      "Space",      0.0f, 1.0f, 0.5f, "",     0 },
    { "width",      "Width",      0.0f, 1.0f, 0.8f, "",     0 },
    { "octave",     "Octave",    -2.0f, 2.0f, 0.0f, "oct",  1 },
    { "transpose",  "Transpose", -12.0f, 12.0f, 0.0f, "st", 0 },
    { "dz_prog",    "Designer Prog", 0.0f, 16.0f, 0.0f, "", 1 },
    { "dz_pad",     "Pad",        0.0f, 15.0f, 0.0f, "",    1 },
    { "dz_kind",    "Instrument", 0.0f, 17.0f, 12.0f, "",   1 },
    { "dz_freq",    "Freq",       20.0f, 12000.0f, 440.0f, "Hz", 0 },
    { "dz_p1",      "P1",         0.0f, 24.0f, 0.5f, "",    0 },
    { "dz_p2",      "P2",         0.0f, 24.0f, 0.0f, "",    0 },
    { "dz_pan",     "Pan",       -1.0f, 1.0f, 0.0f, "",     0 },
    { "dz_level",   "Level",      0.05f, 2.0f, 1.0f, "",    0 },
    { "dz_commit",  "Designer Commit", 0.0f, 1000000.0f, 0.0f, "", 1 },
    { "dz_w",       "Geo Width",  1.0f, 200.0f, 30.0f, "cm", 0 },
    { "dz_h",       "Geo Height", 1.0f, 200.0f, 40.0f, "cm", 0 },
    { "dz_d",       "Geo Depth",  1.0f, 200.0f, 30.0f, "cm", 0 },
    { "dz_wall",    "Geo Wall",   0.0f, 30.0f, 8.0f, "mm",  0 },
    { "dz_tension", "Geo Tension", 0.0f, 1.0f, 0.5f, "",    0 },
    { "dz_damp",    "Geo Damping", 0.0f, 1.0f, 0.5f, "",    0 },
    { "dz_strike",  "Geo Strike", 0.0f, 1.0f, 0.5f, "",    0 },
    { "dz_material","Geo Material", 0.0f, 7.0f, 0.0f, "",   1 },
    { "dz_shape",   "Geo Shape",  0.0f, 4.0f, 0.0f, "",     1 },
    { "dz_wires",   "Geo Wires",  0.0f, 1.0f, 0.0f, "",     0 },
    { "dz_cym_profile",  "Cym Profile",  0.0f, 5.0f, 2.0f, "", 1 },
    { "dz_cym_material", "Cym Material", 0.0f, 3.0f, 0.0f, "", 1 },
    { "dz_cym_diam",     "Cym Diameter", 10.0f, 80.0f, 42.0f, "cm", 0 },
    { "dz_cym_thick",    "Cym Thickness", 0.3f, 4.0f, 1.2f, "mm", 0 },
    { "dz_cym_bell",     "Cym Bell",     0.0f, 1.0f, 0.5f, "", 0 },
    { "dz_cym_wash",     "Cym Wash",     0.0f, 1.0f, 0.5f, "", 0 },
    { "dz_cym_strike",   "Cym Strike",   0.0f, 1.0f, 0.5f, "", 0 },
    { "dz_ens",          "Ensemble",     0.0f, 1.0f, 0.0f, "", 0 },
};

const PdParamDef *pd_param_defs(void) { return PD_PARAM_DEFS; }
int pd_param_count(void) { return PD_PAR_COUNT; }

int pd_param_find(const char *id)
{
    int i;
    if (!id) return -1;
    for (i = 0; i < PD_PAR_COUNT; i++)
        if (strcmp(id, PD_PARAM_DEFS[i].id) == 0) return i;
    return -1;
}

float pd_param_clamp(int id, float value)
{
    const PdParamDef *d;
    if (id < 0 || id >= PD_PAR_COUNT) return value;
    d = &PD_PARAM_DEFS[id];
    if (value != value) value = d->def;
    value = pd_clampf(value, d->min, d->max);
    if (d->is_integer) value = (float)(int)(value + (value >= 0.0f ? 0.5f : -0.5f));
    return value;
}
