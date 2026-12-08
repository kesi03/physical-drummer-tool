/*
 * pd_engine.c - the one translation unit that includes the engine.
 * physical_drummer_impl.h is header-only with static state per inclusion,
 * so it must be included exactly once in the program.
 */

#include <stdlib.h>
#include <string.h>

#include "pd_engine.h"
#include "dsp/physical_drummer_impl.h"

PDEngine *pd_engine_create(void)
{
    PDEngine *e = (PDEngine *)calloc(1, sizeof *e);
    if (e) physical_drummer_init(e, 48000.0f);
    return e;
}

void pd_engine_destroy(PDEngine *e) { free(e); }

void pd_engine_init(PDEngine *e, float sample_rate) { physical_drummer_init(e, sample_rate); }
void pd_engine_set_ctrl(PDEngine *e, const physical_drummer_ctrl *ctrl) { physical_drummer_set_ctrl(e, ctrl); }
void pd_engine_set_program(PDEngine *e, int program) { physical_drummer_set_program(e, program); }
void pd_engine_note_on(PDEngine *e, int note, int velocity) { physical_drummer_note_on(e, note, velocity); }
void pd_engine_note_off(PDEngine *e, int note) { physical_drummer_note_off(e, note); }
void pd_engine_all_off(PDEngine *e) { physical_drummer_all_off(e); }
void pd_engine_render(PDEngine *e, float *outL, float *outR, int frames) { physical_drummer_render(e, outL, outR, frames); }
int  pd_engine_voices(const PDEngine *e) { return physical_drummer_voices(e); }

void pd_engine_design_set(PDEngine *e, int program, int pad, int kind, float freq,
                          float p1, float p2, float pan, float level)
{
    physical_drummer_design_set(e, program, pad, kind, freq, p1, p2, pan, level);
}

void pd_engine_design_set_geometry(PDEngine *e, int program, int pad, float width, float height, float depth,
                                   float wall, float tension, float damping, float strike,
                                   float wires, int material, int shape)
{
    physical_drummer_design_set_geometry(e, program, pad, width, height, depth,
                                         wall, tension, damping, strike, wires, material, shape);
}

void pd_engine_design_set_cymbal_geometry(PDEngine *e, int program, int pad, int profile, int material,
                                          float diameter, float thickness, float bell,
                                          float wash, float strike)
{
    physical_drummer_design_set_cymbal_geometry(e, program, pad, profile, material,
                                                diameter, thickness, bell, wash, strike);
}

void pd_engine_design_clear_all(PDEngine *e) { physical_drummer_design_clear_all(e); }

void pd_engine_design_set_ensemble(PDEngine *e, int program, int pad, float ens)
{
    physical_drummer_design_set_ensemble(e, program, pad, ens);
}

int pd_engine_design_get(const PDEngine *e, int program, int pad, PDDesignSlot *out)
{
    return physical_drummer_design_get(e, program, pad, out);
}

/* ---- factory tables -------------------------------------------------------- */

int pd_engine_program_count(void) { return PD_PRESET_COUNT; }

const char *pd_engine_program_name(int program)
{
    if (program < 0 || program >= PD_PRESET_COUNT) return "";
    return PD_PROGRAM_NAMES[program];
}

int pd_engine_is_pad_program(int program) { return pd_is_pad_preset(program); }
int pd_engine_pad_note(int program, int pad) { return pd_pad_note(program, pad); }
int pd_engine_root_note(int program) { return pd_root_note(program); }

void pd_engine_load_preset(int program, physical_drummer_ctrl *out)
{
    if (out) pd_load_preset(program, out);
}

static const char *const PD_KIND_NAMES[18] =
{
    "Factory", "Kick", "Snare", "Clap", "Hi-hat closed", "Hi-hat open", "Cymbal",
    "Drum skin", "Wood", "Metal / bar", "Shaker", "Bar", "Membrane drum",
    "Guiro", "Whistle", "Cuica", "Geometry drum", "Physical cymbal"
};

int pd_engine_kind_count(void) { return 18; }

const char *pd_engine_kind_name(int kind)
{
    if (kind < 0 || kind > 17) return "Membrane drum";
    return PD_KIND_NAMES[kind];
}

int pd_engine_kind_is_geometry(int kind) { return kind == K_GEOM; }
int pd_engine_kind_is_cymbal(int kind) { return kind == K_GEOM_CYM; }

static const char *const PD_GM_NAMES[47] =
{
    "Acoustic Bass Drum", "Bass Drum 1", "Side Stick", "Acoustic Snare", "Hand Clap",
    "Electric Snare", "Low Floor Tom", "Closed Hi-Hat", "High Floor Tom", "Pedal Hi-Hat",
    "Low Tom", "Open Hi-Hat", "Low-Mid Tom", "Hi-Mid Tom", "Crash Cymbal 1",
    "High Tom", "Ride Cymbal 1", "Chinese Cymbal", "Ride Bell", "Tambourine",
    "Splash Cymbal", "Cowbell", "Crash Cymbal 2", "Vibraslap", "Ride Cymbal 2",
    "Hi Bongo", "Low Bongo", "Mute Hi Conga", "Open Hi Conga", "Low Conga",
    "High Timbale", "Low Timbale", "High Agogo", "Low Agogo", "Cabasa",
    "Maracas", "Short Whistle", "Long Whistle", "Short Guiro", "Long Guiro",
    "Claves", "Hi Wood Block", "Low Wood Block", "Mute Cuica", "Open Cuica",
    "Mute Triangle", "Open Triangle"
};

const char *pd_engine_gm_name(int note)
{
    if (note < 35 || note > 81) return "";
    return PD_GM_NAMES[note - 35];
}

static void pd_slot_from_instr(const PDInstr *in, PDDesignSlot *out)
{
    pd_zero(out, (int)sizeof *out);
    if (!in) return;
    out->kind = in->kind;
    out->freq = in->freq; out->p1 = in->p1; out->p2 = in->p2;
    out->pan = in->pan; out->gain = in->gain > 0.0f ? in->gain : 1.0f;
    out->ens = in->ens;
}

int pd_engine_gm_instrument(int note, PDDesignSlot *out)
{
    const PDInstr *in;
    if (!out || note < 35 || note > 81) return 0;
    in = &GM_DRUMS[note - 35];
    if (in->kind == K_NONE) return 0;
    pd_slot_from_instr(in, out);
    return 1;
}

int pd_engine_factory_pad(int program, int pad, PDDesignSlot *out)
{
    const PDInstr *in;
    if (!out || pad < 0 || pad > 15) return 0;
    if (program < 0 || program >= PD_PRESET_COUNT) program = PD_ROCK_KIT;
    if (!pd_is_pad_preset(program))
    {
        pd_zero(out, (int)sizeof *out);
        out->kind = (uint8_t)K_BAR;
        out->gain = 1.0f;
        return 1;
    }
    switch (program)
    {
    case PD_LATIN:      in = &KIT_LATIN[pad]; break;
    case PD_WOOD:       in = &KIT_WOOD[pad]; break;
    case PD_METAL:      in = &KIT_METAL[pad]; break;
    case PD_SALSA:      in = &KIT_SALSA[pad]; break;
    case PD_ORCHESTRAL: in = &KIT_ORCH[pad]; break;
    case PD_FOLK:       in = &KIT_FOLK[pad]; break;
    default:            in = &KIT_ROCK[pad]; break;
    }
    pd_slot_from_instr(in, out);
    return out->kind != 0;
}

static const char *const PD_MODAL_NAMES[MP_COUNT] =
{
    "Steel Drum", "Handpan", "Tongue Drum", "Marimba", "Vibraphone",
    "Glockenspiel", "Tubular Bell", "Cowbell", "Triangle", "Agogo",
    "Wood Block", "Log Drum", "Timbale Shell", "Gong", "Xylophone"
};

int pd_engine_modal_preset_count(void) { return MP_COUNT; }

const char *pd_engine_modal_preset_name(int index)
{
    if (index < 0 || index >= MP_COUNT) return "";
    return PD_MODAL_NAMES[index];
}

static const char *const PD_MATERIAL_NAMES2[MATERIAL_COUNT] =
{
    "Maple", "Birch", "Mahogany", "Oak", "Steel", "Brass", "Aluminium", "Acrylic"
};

const char *pd_engine_material_name(int index)
{
    if (index < 0 || index >= MATERIAL_COUNT) return "";
    return PD_MATERIAL_NAMES2[index];
}

static const char *const PD_SHAPE_NAMES2[SHAPE_COUNT] =
{
    "Cylinder", "Box", "Bell", "Bar", "Tube"
};

const char *pd_engine_shape_name(int index)
{
    if (index < 0 || index >= SHAPE_COUNT) return "";
    return PD_SHAPE_NAMES2[index];
}

static const char *const PD_CYM_PROFILE_NAMES2[CYMBAL_PROFILE_COUNT] =
{
    "Hi-hat closed", "Hi-hat open", "Crash", "Ride", "Splash", "China"
};

const char *pd_engine_cym_profile_name(int index)
{
    if (index < 0 || index >= CYMBAL_PROFILE_COUNT) return "";
    return PD_CYM_PROFILE_NAMES2[index];
}

static const char *const PD_CYM_MATERIAL_NAMES2[CYM_MAT_COUNT] =
{
    "B20 bronze", "B8 bronze", "Brass", "Nickel silver"
};

const char *pd_engine_cym_material_name(int index)
{
    if (index < 0 || index >= CYM_MAT_COUNT) return "";
    return PD_CYM_MATERIAL_NAMES2[index];
}

int pd_engine_geometry_shape_count(void) { return SHAPE_COUNT; }
int pd_engine_geometry_material_count(void) { return MATERIAL_COUNT; }
int pd_engine_cym_profile_count(void) { return CYMBAL_PROFILE_COUNT; }
int pd_engine_cym_material_count(void) { return CYM_MAT_COUNT; }
