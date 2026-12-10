#ifndef PD_INSTANCE_H
#define PD_INSTANCE_H

/*
 * pd_instance.h - one plugin instance: engine + parameters + patch.
 *
 * Threading: every entry point takes an internal spinlock, so the audio
 * thread (process), the host (set_param, state save/load) and the GUI
 * (edits, audition notes, import/export capture) can call freely.
 * Critical sections are short; file IO must happen outside (capture a
 * PDPatch, then write it).
 */

#include <stdint.h>

#include "pd_patch.h"
#include "pd_params.h"
#include "dsp/physical_drummer.h"

typedef struct PdInstance PdInstance;

typedef struct
{
    uint32_t frame;
    uint8_t status, data1, data2;   /* raw MIDI bytes */
} PdMidiEvent;

PdInstance *pd_instance_create(void);
void        pd_instance_destroy(PdInstance *inst);

void   pd_instance_set_sample_rate(PdInstance *inst, double sample_rate);
double pd_instance_get_sample_rate(PdInstance *inst);

/* Host parameter path (clamped to the parameter's range). */
void   pd_instance_set_param(PdInstance *inst, int id, double value);
double pd_instance_get_param(PdInstance *inst, int id);
void   pd_instance_get_params(PdInstance *inst, float *out);   /* [PD_PAR_COUNT] */

/* Audio. outL/outR are frames long and fully overwritten. */
void   pd_instance_process(PdInstance *inst, float *outL, float *outR, int frames,
                           const PdMidiEvent *events, int num_events);

/* GUI audition notes: queued and played at the next block boundary. */
void   pd_instance_push_note(PdInstance *inst, int note, int velocity);
void   pd_instance_all_notes_off(PdInstance *inst);

/* PatchWorking copy. apply replaces program/controls/designs; capture
   reads the live state back into a PDPatch for export/state. */
int  pd_instance_apply_patch(PdInstance *inst, const PDPatch *patch);
int  pd_instance_capture_patch(PdInstance *inst, PDPatch *out);
int  pd_instance_is_dirty(PdInstance *inst);
void pd_instance_set_patch_name(PdInstance *inst, const char *name);
void pd_instance_set_patch_category(PdInstance *inst, int category);
void pd_instance_set_pad_name(PdInstance *inst, int pad, const char *name);
/* Copy the working patch under a new name/category in the mirror (the
   editor's "Copy preset" action; also marks it dirty so it can be
   exported/saved as a distinct patch). Category -1 keeps the current. */
void pd_instance_copy_preset(PdInstance *inst, const char *new_name, int category);

/* Recent MIDI note-ons for the editor's pad flash. seq is the counter
   value to read; returns 1 + fills when available. */
unsigned pd_instance_noteon_count(PdInstance *inst);
int  pd_instance_noteon_get(PdInstance *inst, unsigned seq, int *note_out, int *pad_out);

/* Drum Designer slots for one program (editor path). */
void pd_instance_design_set_slot(PdInstance *inst, int program, int pad, const PDDesignSlot *slot);
int  pd_instance_design_get_slot(PdInstance *inst, int program, int pad, PDDesignSlot *out);

#endif
