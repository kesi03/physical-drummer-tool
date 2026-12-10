/*
 * pd_instance.c - see pd_instance.h.
 */

#include <stdlib.h>
#include <string.h>

/* Spinlock on the same atomics CPLUG uses: MSVC has no usable <stdatomic.h>
   without extra flags, so go through InterlockedExchange there. */
#if defined(_MSC_VER) && !defined(__clang__)
extern long _InterlockedExchange(long volatile *Target, long Value);
static int pd_atomic_exchange(volatile int *p, int v)
{
    return (int)_InterlockedExchange((volatile long *)p, (long)v);
}
#define PD_SPINLOCK_INIT 0
#else
#include <stdatomic.h>
static int pd_atomic_exchange(volatile int *p, int v)
{
    return atomic_exchange_explicit((_Atomic int *)p, v, memory_order_seq_cst);
}
#define PD_SPINLOCK_INIT 0
#endif

#include "pd_instance.h"
#include "pd_engine.h"
#include "dsp/pd_math.h"

#define PD_NOTE_QUEUE 256

typedef struct PdNoteEv { int16_t note, vel; } PdNoteEv;

struct PdInstance
{
    PDEngine *engine;
    double sample_rate;
    volatile int lock;          /* spinlock word (0 = free); see pd_atomic_exchange */
    float params[PD_PAR_COUNT];
    PDPatch patch;              /* mirror: name, category, pad names, uuid */
    int dirty;
    uint32_t uuid_seed;

    PdNoteEv queue[PD_NOTE_QUEUE];
    int q_head, q_tail;

    float *scratch_l, *scratch_r;
    int scratch_cap;

    physical_drummer_ctrl last_ctrl;
    int last_ctrl_valid;
};

static void pd_lock(PdInstance *inst)
{
    while (pd_atomic_exchange(&inst->lock, 1) != 0) { }
}

static void pd_unlock(PdInstance *inst)
{
    (void)pd_atomic_exchange(&inst->lock, 0);
}

/* patch.ctrl[] order -> parameter ids */
static const int PD_CTRL_PAR[12] =
{
    PD_PAR_BRIGHTNESS, PD_PAR_DECAY, PD_PAR_HARDNESS, PD_PAR_BODY,
    PD_PAR_BODY_Q, PD_PAR_METALLIC, PD_PAR_HUMANIZE, PD_PAR_REVERB,
    PD_PAR_SPACE, PD_PAR_WIDTH, PD_PAR_TUNE, PD_PAR_TRANSPOSE
};

static void pd_build_ctrl(const PdInstance *inst, physical_drummer_ctrl *c)
{
    c->brightness = inst->params[PD_PAR_BRIGHTNESS];
    c->decay      = inst->params[PD_PAR_DECAY];
    c->hardness   = inst->params[PD_PAR_HARDNESS];
    c->body       = inst->params[PD_PAR_BODY];
    c->body_q     = inst->params[PD_PAR_BODY_Q];
    c->metallic   = inst->params[PD_PAR_METALLIC];
    c->humanize   = inst->params[PD_PAR_HUMANIZE];
    c->reverb     = inst->params[PD_PAR_REVERB];
    c->space      = inst->params[PD_PAR_SPACE];
    c->width      = inst->params[PD_PAR_WIDTH];
    c->tune       = inst->params[PD_PAR_TUNE];
    c->transpose  = inst->params[PD_PAR_TRANSPOSE];
}

static int pd_ctrl_equal(const physical_drummer_ctrl *a, const physical_drummer_ctrl *b)
{
    return memcmp(a, b, sizeof *a) == 0;
}

static void pd_refresh_staging_locked(PdInstance *inst)
{
    int prog = (int)inst->params[PD_PAR_DZ_PROG];
    int pad  = (int)inst->params[PD_PAR_DZ_PAD];
    PDDesignSlot ds;
    int designed = pd_engine_design_get(inst->engine, prog, pad, &ds);
    if (!designed)
    {
        PDDesignSlot fs;
        if (pd_engine_factory_pad(prog, pad, &fs))
        {
            float kind = 0.0f;
            ds = fs;
            inst->params[PD_PAR_DZ_KIND] = kind;
        }
    }
    else
    {
        inst->params[PD_PAR_DZ_KIND] = (float)ds.kind;
    }
    inst->params[PD_PAR_DZ_FREQ]  = ds.freq;
    inst->params[PD_PAR_DZ_P1]    = ds.p1;
    inst->params[PD_PAR_DZ_P2]    = ds.p2;
    inst->params[PD_PAR_DZ_PAN]   = ds.pan;
    inst->params[PD_PAR_DZ_LEVEL] = ds.gain > 0.0f ? ds.gain : 1.0f;
    inst->params[PD_PAR_DZ_ENS]   = ds.ens;
    inst->params[PD_PAR_DZ_W]     = ds.geo.width;
    inst->params[PD_PAR_DZ_H]     = ds.geo.height;
    inst->params[PD_PAR_DZ_D]     = ds.geo.depth;
    inst->params[PD_PAR_DZ_WALL]  = ds.geo.wallThickness;
    inst->params[PD_PAR_DZ_TENSION] = ds.geo.tension;
    inst->params[PD_PAR_DZ_DAMP]  = ds.geo.damping;
    inst->params[PD_PAR_DZ_STRIKE] = ds.geo.strikePos;
    inst->params[PD_PAR_DZ_MATERIAL] = (float)ds.geo.material;
    inst->params[PD_PAR_DZ_SHAPE] = (float)ds.geo.shape;
    inst->params[PD_PAR_DZ_WIRES] = ds.geo.wires;
    inst->params[PD_PAR_DZ_CYM_PROFILE]  = (float)ds.cym.profile;
    inst->params[PD_PAR_DZ_CYM_MATERIAL] = (float)ds.cym.material;
    inst->params[PD_PAR_DZ_CYM_DIAM]   = ds.cym.diameter;
    inst->params[PD_PAR_DZ_CYM_THICK]  = ds.cym.thickness;
    inst->params[PD_PAR_DZ_CYM_BELL]   = ds.cym.bell;
    inst->params[PD_PAR_DZ_CYM_WASH]   = ds.cym.wash;
    inst->params[PD_PAR_DZ_CYM_STRIKE] = ds.cym.strike;
}

static void pd_apply_slot_locked(PdInstance *inst, int program, int pad, const PDDesignSlot *ds)
{
    if (!ds) return;
    if (ds->kind == 16)
    {
        pd_engine_design_set_geometry(inst->engine, program, pad,
            ds->geo.width, ds->geo.height, ds->geo.depth, ds->geo.wallThickness,
            ds->geo.tension, ds->geo.damping, ds->geo.strikePos, ds->geo.wires,
            (int)ds->geo.material, (int)ds->geo.shape);
    }
    if (ds->kind == 17)
    {
        pd_engine_design_set_cymbal_geometry(inst->engine, program, pad,
            ds->cym.profile, ds->cym.material, ds->cym.diameter, ds->cym.thickness,
            ds->cym.bell, ds->cym.wash, ds->cym.strike);
    }
    pd_engine_design_set(inst->engine, program, pad, ds->kind,
                         ds->freq, ds->p1, ds->p2, ds->pan, ds->gain > 0.0f ? ds->gain : 1.0f);
    pd_engine_design_set_ensemble(inst->engine, program, pad, ds->ens);
    if (program == inst->patch.program && inst->patch.program == (int)inst->params[PD_PAR_PROGRAM])
    {
        PDStoredInstr *si = &inst->patch.slots[pad];
        si->kind = ds->kind;
        si->freq = ds->freq; si->p1 = ds->p1; si->p2 = ds->p2;
        si->pan = ds->pan; si->gain = ds->gain > 0.0f ? ds->gain : 1.0f;
        if (ds->kind == 16) inst->patch.geo[pad] = ds->geo;
        else pd_zero(&inst->patch.geo[pad], (int)sizeof inst->patch.geo[pad]);
        if (ds->kind == 17) inst->patch.cym[pad] = ds->cym;
        else pd_zero(&inst->patch.cym[pad], (int)sizeof inst->patch.cym[pad]);
        inst->patch.ens[pad] = ds->ens;
    }
}

static void pd_apply_staging_locked(PdInstance *inst)
{
    PDDesignSlot ds;
    int prog = (int)inst->params[PD_PAR_DZ_PROG];
    int pad  = (int)inst->params[PD_PAR_DZ_PAD];
    pd_zero(&ds, (int)sizeof ds);
    ds.kind = (uint8_t)inst->params[PD_PAR_DZ_KIND];
    ds.freq = inst->params[PD_PAR_DZ_FREQ];
    ds.p1   = inst->params[PD_PAR_DZ_P1];
    ds.p2   = inst->params[PD_PAR_DZ_P2];
    ds.pan  = inst->params[PD_PAR_DZ_PAN];
    ds.gain = inst->params[PD_PAR_DZ_LEVEL];
    ds.ens  = inst->params[PD_PAR_DZ_ENS];
    ds.geo.width = inst->params[PD_PAR_DZ_W];
    ds.geo.height = inst->params[PD_PAR_DZ_H];
    ds.geo.depth = inst->params[PD_PAR_DZ_D];
    ds.geo.wallThickness = inst->params[PD_PAR_DZ_WALL];
    ds.geo.tension = inst->params[PD_PAR_DZ_TENSION];
    ds.geo.damping = inst->params[PD_PAR_DZ_DAMP];
    ds.geo.strikePos = inst->params[PD_PAR_DZ_STRIKE];
    ds.geo.material = (PDMaterial)(int)inst->params[PD_PAR_DZ_MATERIAL];
    ds.geo.shape = (PDShape)(int)inst->params[PD_PAR_DZ_SHAPE];
    ds.geo.wires = inst->params[PD_PAR_DZ_WIRES];
    ds.cym.profile = (int)inst->params[PD_PAR_DZ_CYM_PROFILE];
    ds.cym.material = (int)inst->params[PD_PAR_DZ_CYM_MATERIAL];
    ds.cym.diameter = inst->params[PD_PAR_DZ_CYM_DIAM];
    ds.cym.thickness = inst->params[PD_PAR_DZ_CYM_THICK];
    ds.cym.bell = inst->params[PD_PAR_DZ_CYM_BELL];
    ds.cym.wash = inst->params[PD_PAR_DZ_CYM_WASH];
    ds.cym.strike = inst->params[PD_PAR_DZ_CYM_STRIKE];
    pd_apply_slot_locked(inst, prog, pad, &ds);
    inst->dirty = 1;
}

static void pd_refresh_mirror_slots_locked(PdInstance *inst)
{
    int pad;
    int prog = inst->patch.program;
    for (pad = 0; pad < PD_PATCH_SLOTS; pad++)
    {
        PDDesignSlot ds;
        pd_engine_design_get(inst->engine, prog, pad, &ds);
        inst->patch.slots[pad].kind = ds.kind;
        inst->patch.slots[pad].freq = ds.freq;
        inst->patch.slots[pad].p1 = ds.p1;
        inst->patch.slots[pad].p2 = ds.p2;
        inst->patch.slots[pad].pan = ds.pan;
        inst->patch.slots[pad].gain = ds.kind ? ds.gain : 1.0f;
        inst->patch.geo[pad] = ds.geo;
        inst->patch.cym[pad] = ds.cym;
        inst->patch.ens[pad] = ds.ens;
    }
}

/* ---- lifecycle --------------------------------------------------------------- */

PdInstance *pd_instance_create(void)
{
    PdInstance *inst = (PdInstance *)calloc(1, sizeof *inst);
    const PdParamDef *defs;
    int i;
    if (!inst) return NULL;
    inst->engine = pd_engine_create();
    if (!inst->engine) { free(inst); return NULL; }
    inst->sample_rate = 48000.0;
    defs = pd_param_defs();
    for (i = 0; i < PD_PAR_COUNT; i++) inst->params[i] = defs[i].def;
    pd_patch_init_factory(&inst->patch, PD_ROCK_KIT);
    inst->params[PD_PAR_DZ_PROG] = 0.0f;
    inst->params[PD_PAR_DZ_PAD] = 0.0f;
    pd_refresh_staging_locked(inst);
    /* a little room for the scratch buffers */
    inst->scratch_cap = 4096;
    inst->scratch_l = (float *)malloc(sizeof(float) * (size_t)inst->scratch_cap);
    inst->scratch_r = (float *)malloc(sizeof(float) * (size_t)inst->scratch_cap);
    return inst;
}

void pd_instance_destroy(PdInstance *inst)
{
    if (!inst) return;
    pd_engine_destroy(inst->engine);
    free(inst->scratch_l);
    free(inst->scratch_r);
    free(inst);
}

void pd_instance_set_sample_rate(PdInstance *inst, double sample_rate)
{
    if (!inst) return;
    if (!(sample_rate > 0.0)) sample_rate = 48000.0;
    pd_lock(inst);
    inst->sample_rate = sample_rate;
    /* Engine init preserves designer slots; program/controls are reapplied. */
    pd_engine_init(inst->engine, (float)sample_rate);
    pd_engine_set_program(inst->engine, (int)inst->params[PD_PAR_PROGRAM]);
    inst->last_ctrl_valid = 0;
    inst->q_head = inst->q_tail = 0;
    pd_unlock(inst);
}

double pd_instance_get_sample_rate(PdInstance *inst)
{
    double sr = 48000.0;
    if (!inst) return sr;
    pd_lock(inst);
    sr = inst->sample_rate;
    pd_unlock(inst);
    return sr;
}

/* ---- parameters -------------------------------------------------------------- */

void pd_instance_set_param(PdInstance *inst, int id, double value)
{
    float v;
    int is_dz;
    if (!inst || id < 0 || id >= PD_PAR_COUNT) return;
    v = pd_param_clamp(id, (float)value);
    is_dz = id >= PD_PAR_DZ_PROG;
    pd_lock(inst);
    inst->params[id] = v;
    if (id == PD_PAR_PROGRAM)
    {
        pd_engine_set_program(inst->engine, (int)v);
        /* Designed slots are per-program and are restored by the
           editor when switching (factory = cleared, blue = its own
           slots). Mirror them now so capture matches the engine. */
        inst->patch.program = (int)v;
        pd_refresh_mirror_slots_locked(inst);
        /* Pad names follow the program: factory names, cleared titles. */
        {
            int pad;
            for (pad = 0; pad < PD_PATCH_SLOTS; pad++)
                inst->patch.padNames[pad][0] = 0;
        }
        pd_refresh_staging_locked(inst);
        inst->dirty = 1;
    }
    else if (id == PD_PAR_DZ_PROG || id == PD_PAR_DZ_PAD)
    {
        pd_refresh_staging_locked(inst);
    }
    else if (id == PD_PAR_DZ_COMMIT)
    {
        pd_apply_staging_locked(inst);
    }
    else if (!is_dz)
    {
        inst->dirty = 1;
    }
    pd_unlock(inst);
}

double pd_instance_get_param(PdInstance *inst, int id)
{
    double v = 0.0;
    if (!inst || id < 0 || id >= PD_PAR_COUNT) return 0.0;
    pd_lock(inst);
    v = inst->params[id];
    pd_unlock(inst);
    return v;
}

void pd_instance_get_params(PdInstance *inst, float *out)
{
    if (!inst || !out) return;
    pd_lock(inst);
    memcpy(out, inst->params, sizeof inst->params);
    pd_unlock(inst);
}

/* ---- notes ------------------------------------------------------------------- */

void pd_instance_push_note(PdInstance *inst, int note, int velocity)
{
    int next;
    if (!inst) return;
    if (note < 0) note = 0;
    if (note > 127) note = 127;
    if (velocity < 0) velocity = 0;
    if (velocity > 127) velocity = 127;
    pd_lock(inst);
    next = (inst->q_tail + 1) & (PD_NOTE_QUEUE - 1);
    if (next != inst->q_head)
    {
        inst->queue[inst->q_tail].note = (int16_t)note;
        inst->queue[inst->q_tail].vel = (int16_t)velocity;
        inst->q_tail = next;
    }
    pd_unlock(inst);
}

void pd_instance_all_notes_off(PdInstance *inst)
{
    if (!inst) return;
    pd_lock(inst);
    pd_engine_all_off(inst->engine);
    pd_unlock(inst);
}

static int pd_translate_note(const PdInstance *inst, int note)
{
    int prog = (int)inst->params[PD_PAR_PROGRAM];
    if (!pd_engine_is_pad_program(prog))
    {
        note += (int)inst->params[PD_PAR_OCTAVE] * 12;
        if (note < 0) note = 0;
        if (note > 127) note = 127;
    }
    return note;
}

static void pd_apply_midi_locked(PdInstance *inst, int status, int data1, int data2)
{
    int kind = status & 0xF0;
    if (kind == 0x90 && data2 > 0)
    {
        pd_engine_note_on(inst->engine, pd_translate_note(inst, data1), data2);
    }
    else if (kind == 0x80 || kind == 0x90)
    {
        pd_engine_note_off(inst->engine, pd_translate_note(inst, data1));
    }
    else if (kind == 0xB0 && (data1 == 120 || data1 == 123))
    {
        pd_engine_all_off(inst->engine);
    }
}

static float pd_limit(float x)
{
    float a = x < 0.0f ? -x : x;
    float over, y;
    if (a <= 1.0f) return x;
    over = a - 1.0f;
    y = (1.0f + over / (1.0f + over * 2.0f)) * 0.6666667f;
    return x < 0.0f ? -y : y;
}

void pd_instance_process(PdInstance *inst, float *outL, float *outR, int frames,
                         const PdMidiEvent *events, int num_events)
{
    physical_drummer_ctrl ctrl;
    int pos = 0, ev = 0, i;
    PdNoteEv queued[PD_NOTE_QUEUE];
    int n_queued = 0;
    float master;

    if (!inst || !outL || !outR || frames <= 0) return;
    if (!events) num_events = 0;

    pd_lock(inst);

    pd_build_ctrl(inst, &ctrl);
    if (!inst->last_ctrl_valid || !pd_ctrl_equal(&inst->last_ctrl, &ctrl))
    {
        pd_engine_set_ctrl(inst->engine, &ctrl);
        inst->last_ctrl = ctrl;
        inst->last_ctrl_valid = 1;
    }

    while (inst->q_head != inst->q_tail && n_queued < PD_NOTE_QUEUE)
    {
        queued[n_queued++] = inst->queue[inst->q_head];
        inst->q_head = (inst->q_head + 1) & (PD_NOTE_QUEUE - 1);
    }

    if (frames > inst->scratch_cap)
    {
        float *nl = (float *)realloc(inst->scratch_l, sizeof(float) * (size_t)frames);
        float *nr = (float *)realloc(inst->scratch_r, sizeof(float) * (size_t)frames);
        if (nl) inst->scratch_l = nl;
        if (nr) inst->scratch_r = nr;
        if (nl && nr) inst->scratch_cap = frames;
    }

    /* GUI audition notes first (frame 0), then host MIDI at its frames. */
    for (i = 0; i < n_queued; i++)
    {
        if (queued[i].vel > 0)
            pd_engine_note_on(inst->engine, pd_translate_note(inst, queued[i].note), queued[i].vel);
        else
            pd_engine_note_off(inst->engine, pd_translate_note(inst, queued[i].note));
    }

    memset(outL, 0, sizeof(float) * (size_t)frames);
    memset(outR, 0, sizeof(float) * (size_t)frames);

    while (ev < num_events)
    {
        int at = (int)events[ev].frame;
        if (at < pos) at = pos;
        if (at > frames) at = frames;
        if (at > pos)
        {
            int seg = at - pos;
            while (seg > 0)
            {
                int n = seg < inst->scratch_cap ? seg : inst->scratch_cap;
                pd_engine_render(inst->engine, inst->scratch_l, inst->scratch_r, n);
                for (i = 0; i < n; i++)
                {
                    outL[pos + i] += inst->scratch_l[i];
                    outR[pos + i] += inst->scratch_r[i];
                }
                pos += n;
                seg -= n;
            }
        }
        /* apply every event at this frame */
        while (ev < num_events && (int)events[ev].frame <= pos)
        {
            pd_apply_midi_locked(inst, events[ev].status, events[ev].data1, events[ev].data2);
            ev++;
        }
        if (pos >= frames) break;
    }
    if (pos < frames)
    {
        if (pos == 0 && ev >= num_events && inst->scratch_cap >= frames)
        {
            /* fast path: render straight into the caller's buffers */
            pd_engine_render(inst->engine, outL, outR, frames);
        }
        else
        {
            int seg = frames - pos;
            while (seg > 0)
            {
                int n = seg < inst->scratch_cap ? seg : inst->scratch_cap;
                pd_engine_render(inst->engine, inst->scratch_l, inst->scratch_r, n);
                for (i = 0; i < n; i++)
                {
                    outL[pos + i] += inst->scratch_l[i];
                    outR[pos + i] += inst->scratch_r[i];
                }
                pos += n;
                seg -= n;
            }
        }
    }
    else if (pos == 0)
    {
        pd_engine_render(inst->engine, outL, outR, 0);
    }

    master = inst->params[PD_PAR_MASTER];
    for (i = 0; i < frames; i++)
    {
        outL[i] = pd_limit(outL[i] * master);
        outR[i] = pd_limit(outR[i] * master);
    }

    pd_unlock(inst);
}

/* ---- patch capture / apply ----------------------------------------------------- */

int pd_instance_capture_patch(PdInstance *inst, PDPatch *out)
{
    int i;
    if (!inst || !out) return -1;
    pd_lock(inst);
    *out = inst->patch;
    out->program = (int)inst->params[PD_PAR_PROGRAM];
    for (i = 0; i < 12; i++) out->ctrl[i] = inst->params[PD_CTRL_PAR[i]];
    out->master = inst->params[PD_PAR_MASTER];
    out->octave = inst->params[PD_PAR_OCTAVE];
    for (i = 0; i < PD_PATCH_SLOTS; i++)
    {
        PDDesignSlot ds;
        pd_engine_design_get(inst->engine, out->program, i, &ds);
        out->slots[i].kind = ds.kind;
        out->slots[i].freq = ds.freq;
        out->slots[i].p1 = ds.p1;
        out->slots[i].p2 = ds.p2;
        out->slots[i].pan = ds.pan;
        out->slots[i].gain = ds.kind ? ds.gain : 1.0f;
        out->geo[i] = ds.geo;
        out->cym[i] = ds.cym;
        out->ens[i] = ds.ens;
    }
    {
        int empty = 1, k;
        for (k = 0; k < 16; k++) if (out->uuid[k]) empty = 0;
        if (empty) pd_patch_make_uuid(out, inst->uuid_seed++ * 7919u + (uint32_t)out->program);
    }
    pd_patch_clean(out);
    pd_patch_seal(out);
    pd_unlock(inst);
    return 0;
}

int pd_instance_apply_patch(PdInstance *inst, const PDPatch *patch)
{
    PDPatch tmp;
    int i;
    if (!inst || !patch) return -1;
    tmp = *patch;
    pd_patch_clean(&tmp);
    pd_lock(inst);
    inst->patch = tmp;
    inst->params[PD_PAR_PROGRAM] = (float)tmp.program;
    inst->params[PD_PAR_MASTER] = tmp.master;
    inst->params[PD_PAR_OCTAVE] = tmp.octave;
    for (i = 0; i < 12; i++) inst->params[PD_CTRL_PAR[i]] = tmp.ctrl[i];

    pd_engine_set_program(inst->engine, tmp.program);
    pd_engine_design_clear_all(inst->engine);
    for (i = 0; i < PD_PATCH_SLOTS; i++)
    {
        const PDStoredInstr *si = &tmp.slots[i];
        PDDesignSlot ds;
        if (!si->kind) continue;
        pd_zero(&ds, (int)sizeof ds);
        ds.kind = si->kind;
        ds.freq = si->freq; ds.p1 = si->p1; ds.p2 = si->p2;
        ds.pan = si->pan; ds.gain = si->gain;
        ds.geo = tmp.geo[i];
        ds.cym = tmp.cym[i];
        ds.ens = tmp.ens[i];
        /* pd_apply_slot_locked also writes the mirror; mirror already = tmp */
        pd_apply_slot_locked(inst, tmp.program, i, &ds);
    }
    inst->params[PD_PAR_DZ_PROG] = (float)tmp.program;
    pd_refresh_staging_locked(inst);
    inst->last_ctrl_valid = 0;
    inst->dirty = 0;
    pd_unlock(inst);
    return 0;
}

int pd_instance_is_dirty(PdInstance *inst)
{
    int d = 0;
    if (!inst) return 0;
    pd_lock(inst);
    d = inst->dirty;
    pd_unlock(inst);
    return d;
}

void pd_instance_set_patch_name(PdInstance *inst, const char *name)
{
    if (!inst) return;
    pd_lock(inst);
    pd_patch_sanitize_name(inst->patch.name, PD_PATCH_NAME_MAX, name, inst->patch.name);
    inst->dirty = 1;
    pd_unlock(inst);
}

void pd_instance_set_patch_category(PdInstance *inst, int category)
{
    if (!inst) return;
    pd_lock(inst);
    if (category >= 0 && category < PD_CAT_COUNT)
    {
        inst->patch.category = category;
        inst->dirty = 1;
    }
    pd_unlock(inst);
}

void pd_instance_copy_preset(PdInstance *inst, const char *new_name, int category)
{
    if (!inst) return;
    pd_lock(inst);
    if (new_name && new_name[0])
        pd_patch_sanitize_name(inst->patch.name, PD_PATCH_NAME_MAX, new_name, inst->patch.name);
    if (category >= 0 && category < PD_CAT_COUNT)
        inst->patch.category = category;
    inst->dirty = 1;
    pd_unlock(inst);
}

void pd_instance_set_pad_name(PdInstance *inst, int pad, const char *name)
{
    if (!inst || pad < 0 || pad >= PD_PATCH_SLOTS || !name) return;
    pd_lock(inst);
    /* Pad titles: firmware cleaning (pm_clean_patch), empty stays empty. */
    {
        char *nm = inst->patch.padNames[pad];
        int j = 0, last = 0;
        while (name[j] && j < PD_PAD_NAME_MAX - 1)
        {
            unsigned char c = (unsigned char)name[j];
            if (c < ' ' || c == ':' || c == ';' || c == '|') c = (c == '\t') ? ' ' : '-';
            nm[j] = (char)c;
            if (c != ' ') last = j + 1;
            j++;
        }
        nm[last] = 0;
        if (last == 0) nm[0] = 0;
    }
    inst->dirty = 1;
    pd_unlock(inst);
}

unsigned pd_instance_noteon_count(PdInstance *inst)
{
    unsigned c = 0;
    if (!inst) return 0;
    pd_lock(inst);
    c = pd_engine_noteon_count(inst->engine);
    pd_unlock(inst);
    return c;
}

int pd_instance_noteon_get(PdInstance *inst, unsigned seq, int *note_out, int *pad_out)
{
    int ok = 0;
    if (!inst) return 0;
    pd_lock(inst);
    ok = pd_engine_noteon_get(inst->engine, seq, note_out, pad_out);
    pd_unlock(inst);
    return ok;
}

/* ---- designer slots ------------------------------------------------------------ */

void pd_instance_design_set_slot(PdInstance *inst, int program, int pad, const PDDesignSlot *slot)
{
    if (!inst || !slot || pad < 0 || pad >= PD_PATCH_SLOTS) return;
    pd_lock(inst);
    pd_apply_slot_locked(inst, program, pad, slot);
    if (program == (int)inst->params[PD_PAR_DZ_PROG] && pad == (int)inst->params[PD_PAR_DZ_PAD])
        pd_refresh_staging_locked(inst);
    inst->dirty = 1;
    pd_unlock(inst);
}

int pd_instance_design_get_slot(PdInstance *inst, int program, int pad, PDDesignSlot *out)
{
    int designed = 0;
    if (!inst || !out || pad < 0 || pad >= PD_PATCH_SLOTS) return 0;
    pd_lock(inst);
    designed = pd_engine_design_get(inst->engine, program, pad, out);
    pd_unlock(inst);
    return designed;
}
