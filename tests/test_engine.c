/* test_engine - instance behaviour: render, patch apply/capture, queue. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pd_instance.h"
#include "pd_engine.h"

static int failures;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s (line %d)\n", msg, __LINE__); failures++; } } while (0)

static float peak_of(const float *b, int n)
{
    float pk = 0.0f;
    int i;
    for (i = 0; i < n; i++)
    {
        float a = fabsf(b[i]);
        if (a > pk) pk = a;
        if (b[i] != b[i]) return 1e30f;   /* NaN */
    }
    return pk;
}

static float render_note(PdInstance *inst, float *l, float *r, int note, int vel, int frames)
{
    PdMidiEvent ev;
    ev.frame = 0; ev.status = 0x90; ev.data1 = (uint8_t)note; ev.data2 = (uint8_t)vel;
    memset(l, 0xAA, sizeof(float) * (size_t)frames);   /* process must overwrite */
    memset(r, 0xAA, sizeof(float) * (size_t)frames);
    pd_instance_process(inst, l, r, frames, &ev, 1);
    return peak_of(l, frames) > peak_of(r, frames) ? peak_of(l, frames) : peak_of(r, frames);
}

int main(void)
{
    static float L[16384], R[16384];
    PdInstance *inst = pd_instance_create();
    PDPatch p, cap;
    PDDesignSlot ds;
    int prog;

    CHECK(inst != NULL, "instance create");
    pd_instance_set_sample_rate(inst, 48000.0);

    /* every program sounds on its root / first pad */
    for (prog = 0; prog < pd_engine_program_count(); prog++)
    {
        PDPatch fp;
        float pk;
        pd_patch_init_factory(&fp, prog);
        pd_instance_apply_patch(inst, &fp);
        if (pd_engine_is_pad_program(prog))
            pk = render_note(inst, L, R, pd_engine_pad_note(prog, 0), 127, 8192);
        else
            pk = render_note(inst, L, R, pd_engine_root_note(prog), 127, 8192);
        if (!(pk > 0.02f && pk < 1e20f))
        {
            printf("FAIL: program %d (%s) peak %.4f\n", prog, pd_engine_program_name(prog), pk);
            failures++;
        }
    }

    /* GM notes sound in a pad program; unknown notes stay silent */
    {
        PDPatch fp;
        float pk;
        pd_patch_init_factory(&fp, PD_ROCK_KIT);
        pd_instance_apply_patch(inst, &fp);
        pk = render_note(inst, L, R, 36, 127, 8192);
        CHECK(pk > 0.05f, "GM kick sounds");
        /* fresh instance (no reverb tail) for the silence check */
        {
            PdInstance *fresh = pd_instance_create();
            pd_instance_set_sample_rate(fresh, 48000.0);
            pd_instance_apply_patch(fresh, &fp);
            pk = render_note(fresh, L, R, 10, 127, 2048);
            CHECK(pk < 0.001f, "non-GM note silent in pad program");
            pd_instance_destroy(fresh);
        }
    }

    /* designer slot changes the sound and captures back */
    {
        PDPatch fp;
        float before, after;
        pd_patch_init_factory(&fp, PD_ROCK_KIT);
        pd_instance_apply_patch(inst, &fp);
        before = render_note(inst, L, R, pd_engine_pad_note(0, 0), 127, 8192);
        memset(&ds, 0, sizeof ds);
        ds.kind = 16;
        ds.geo.shape = SHAPE_CYLINDER; ds.geo.material = MATERIAL_STEEL;
        ds.geo.width = 60; ds.geo.height = 45; ds.geo.depth = 40; ds.geo.wallThickness = 10;
        ds.geo.tension = 0.8f; ds.geo.damping = 0.5f; ds.geo.strikePos = 0.5f; ds.geo.wires = 0.0f;
        ds.gain = 1.0f;
        pd_instance_design_set_slot(inst, PD_ROCK_KIT, 0, &ds);
        after = render_note(inst, L, R, pd_engine_pad_note(0, 0), 127, 8192);
        CHECK(before > 0.02f && after > 0.02f && fabsf(before - after) > 1e-4f, "geometry drum changes sound");
        CHECK(pd_instance_capture_patch(inst, &cap) == 0, "capture after design");
        CHECK(cap.slots[0].kind == 16 && fabsf(cap.geo[0].width - 60.0f) < 0.01f, "capture has geometry");
        /* and it survives a JSON roundtrip through apply */
        {
            char *json = (char *)malloc(65536);
            int n = pd_patch_write_json(&cap, json, 65536);
            PDPatch back;
            CHECK(n > 0 && pd_patch_read_json(json, n, &back) == 0, "designed patch json roundtrip");
            pd_instance_apply_patch(inst, &back);
            CHECK(pd_instance_design_get_slot(inst, PD_ROCK_KIT, 0, &ds) == 1 && ds.kind == 16, "slot reapplied");
            free(json);
        }
    }

    /* GUI audition queue */
    {
        PDPatch fp;
        float pk;
        int i;
        pd_patch_init_factory(&fp, PD_ROCK_KIT);
        pd_instance_apply_patch(inst, &fp);
        pd_instance_push_note(inst, pd_engine_pad_note(0, 1), 120);
        pd_instance_process(inst, L, R, 8192, NULL, 0);
        pk = peak_of(L, 8192) > peak_of(R, 8192) ? peak_of(L, 8192) : peak_of(R, 8192);
        CHECK(pk > 0.02f, "queued audition note sounds");
        pd_instance_all_notes_off(inst);
        pd_instance_process(inst, L, R, 512, NULL, 0);
        for (i = 0; i < 512; i++) L[i] = R[i] = 0.0f;   /* silence tail ignored here */
    }

    /* mid-block note timing: event at frame 4000 must not sound before it */
    {
        PDPatch fp;
        PdMidiEvent ev;
        float pk_before = 0.0f, pk_after = 0.0f;
        int i;
        pd_patch_init_factory(&fp, PD_ROCK_KIT);
        pd_instance_apply_patch(inst, &fp);
        {
            int d;
            for (d = 0; d < 8; d++) pd_instance_process(inst, L, R, 16384, NULL, 0);
        }
        ev.frame = 4000; ev.status = 0x90; ev.data1 = 36; ev.data2 = 127;
        pd_instance_process(inst, L, R, 8192, &ev, 1);
        for (i = 0; i < 4000; i++) if (fabsf(L[i]) > pk_before) pk_before = fabsf(L[i]);
        for (i = 4000; i < 8192; i++) if (fabsf(L[i]) > pk_after) pk_after = fabsf(L[i]);
        CHECK(pk_before < 0.001f && pk_after > 0.02f, "sample-accurate note timing");
    }

    /* two instances are independent */
    {
        PdInstance *other = pd_instance_create();
        PDPatch fp;
        float pk_a, pk_b;
        pd_patch_init_factory(&fp, PD_ROCK_KIT);
        pd_instance_apply_patch(inst, &fp);
        pd_instance_apply_patch(other, &fp);
        pd_instance_set_param(other, PD_PAR_MASTER, 0.0);
        pk_a = render_note(inst, L, R, 36, 127, 8192);
        /* render same on other into same buffers (master 0 => silent) */
        pk_b = render_note(other, L, R, 36, 127, 8192);
        CHECK(pk_a > 0.02f && pk_b < 0.001f, "instances independent (master)");
        pd_instance_destroy(other);
    }

    pd_instance_destroy(inst);
    if (failures) { printf("test_engine: %d failures\n", failures); return 1; }
    printf("test_engine: OK\n");
    return 0;
}
