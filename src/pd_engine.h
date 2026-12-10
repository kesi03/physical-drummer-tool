#ifndef PD_ENGINE_H
#define PD_ENGINE_H

/*
 * pd_engine.h - C wrapper around the vendored Physical Drummer engine
 * (src/dsp/physical_drummer_impl.h). One PDEngine per plugin instance;
 * heap allocate it (it holds 64 voices with delay lines).
 */

#include "dsp/physical_drummer.h"

PDEngine *pd_engine_create(void);
void      pd_engine_destroy(PDEngine *e);

void pd_engine_init(PDEngine *e, float sample_rate);
void pd_engine_set_ctrl(PDEngine *e, const physical_drummer_ctrl *ctrl);
void pd_engine_set_program(PDEngine *e, int program);
void pd_engine_note_on(PDEngine *e, int note, int velocity);
void pd_engine_note_off(PDEngine *e, int note);
void pd_engine_all_off(PDEngine *e);
void pd_engine_render(PDEngine *e, float *outL, float *outR, int frames);
int  pd_engine_voices(const PDEngine *e);
/* Recent note-ons (editor pad flash). seq is the counter value to read;
   returns 1 + fills *note_out/*pad_out when available. */
unsigned pd_engine_noteon_count(const PDEngine *e);
int  pd_engine_noteon_get(const PDEngine *e, unsigned seq, int *note_out, int *pad_out);

void pd_engine_design_set(PDEngine *e, int program, int pad, int kind, float freq,
                          float p1, float p2, float pan, float level);
void pd_engine_design_set_geometry(PDEngine *e, int program, int pad, float width, float height, float depth,
                                   float wall, float tension, float damping, float strike,
                                   float wires, int material, int shape);
void pd_engine_design_set_cymbal_geometry(PDEngine *e, int program, int pad, int profile, int material,
                                          float diameter, float thickness, float bell,
                                          float wash, float strike);
void pd_engine_design_clear_all(PDEngine *e);
void pd_engine_design_set_ensemble(PDEngine *e, int program, int pad, float ens);
int  pd_engine_design_get(const PDEngine *e, int program, int pad, PDDesignSlot *out);

/* Factory tables (programs, pads, General MIDI). */
int         pd_engine_program_count(void);
const char *pd_engine_program_name(int program);
int         pd_engine_is_pad_program(int program);
int         pd_engine_pad_note(int program, int pad);
int         pd_engine_root_note(int program);
void        pd_engine_load_preset(int program, physical_drummer_ctrl *out);

int         pd_engine_kind_count(void);
const char *pd_engine_kind_name(int kind);
int         pd_engine_kind_is_geometry(int kind);
int         pd_engine_kind_is_cymbal(int kind);

/* General MIDI percussion notes 35..81. gm_instrument fills a design slot
   (returns 0 when the note has no voice). */
const char *pd_engine_gm_name(int note);
int         pd_engine_gm_instrument(int note, PDDesignSlot *out);

/* The factory instrument sitting on one pad of a pad program. */
int         pd_engine_factory_pad(int program, int pad, PDDesignSlot *out);
const char *pd_engine_factory_pad_name(int program, int pad);  /* "" for keyboard programs */

/* Derived physical-model parameters for the editor's readouts. */
void        pd_engine_geom_derived(const PDGeometry *g, PDAcousticParams *out);
void        pd_engine_cym_derived(const PDCymGeometry *g, PDCymParams *out);

/* Modal preset choices for K_METAL's p1. */
int         pd_engine_modal_preset_count(void);
const char *pd_engine_modal_preset_name(int index);
const char *pd_engine_material_name(int index);
const char *pd_engine_shape_name(int index);
const char *pd_engine_cym_profile_name(int index);
const char *pd_engine_cym_material_name(int index);
int         pd_engine_geometry_shape_count(void);
int         pd_engine_geometry_material_count(void);
int         pd_engine_cym_profile_count(void);
int         pd_engine_cym_material_count(void);

#endif
