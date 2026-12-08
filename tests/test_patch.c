/* test_patch - roundtrips and validation for pd_patch. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pd_patch.h"
#include "pd_engine.h"

static int failures;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s (line %d)\n", msg, __LINE__); failures++; } } while (0)

static int feq(float a, float b) { return fabsf(a - b) < 1e-4f; }

static void compare_patches(const PDPatch *a, const PDPatch *b, const char *what)
{
    int i;
    char msg[128];
    snprintf(msg, sizeof msg, "%s: name", what); CHECK(strcmp(a->name, b->name) == 0, msg);
    snprintf(msg, sizeof msg, "%s: program", what); CHECK(a->program == b->program, msg);
    snprintf(msg, sizeof msg, "%s: category", what); CHECK(a->category == b->category, msg);
    snprintf(msg, sizeof msg, "%s: master/octave", what);
    CHECK(feq(a->master, b->master) && feq(a->octave, b->octave), msg);
    for (i = 0; i < 12; i++)
    {
        snprintf(msg, sizeof msg, "%s: ctrl[%d]", what, i);
        CHECK(feq(a->ctrl[i], b->ctrl[i]), msg);
    }
    for (i = 0; i < PD_PATCH_SLOTS; i++)
    {
        snprintf(msg, sizeof msg, "%s: pad %d kind", what, i);
        CHECK(a->slots[i].kind == b->slots[i].kind, msg);
        if (a->slots[i].kind)
        {
            snprintf(msg, sizeof msg, "%s: pad %d values", what, i);
            CHECK(feq(a->slots[i].freq, b->slots[i].freq) && feq(a->slots[i].p1, b->slots[i].p1) &&
                  feq(a->slots[i].p2, b->slots[i].p2) && feq(a->slots[i].pan, b->slots[i].pan) &&
                  feq(a->slots[i].gain, b->slots[i].gain) && feq(a->ens[i], b->ens[i]), msg);
            if (a->slots[i].kind == 16)
            {
                snprintf(msg, sizeof msg, "%s: pad %d geometry", what, i);
                CHECK(a->geo[i].shape == b->geo[i].shape && a->geo[i].material == b->geo[i].material &&
                      feq(a->geo[i].width, b->geo[i].width) && feq(a->geo[i].height, b->geo[i].height) &&
                      feq(a->geo[i].depth, b->geo[i].depth) && feq(a->geo[i].wallThickness, b->geo[i].wallThickness) &&
                      feq(a->geo[i].tension, b->geo[i].tension) && feq(a->geo[i].damping, b->geo[i].damping) &&
                      feq(a->geo[i].strikePos, b->geo[i].strikePos) && feq(a->geo[i].wires, b->geo[i].wires), msg);
            }
            if (a->slots[i].kind == 17)
            {
                snprintf(msg, sizeof msg, "%s: pad %d cymbal", what, i);
                CHECK(a->cym[i].profile == b->cym[i].profile && a->cym[i].material == b->cym[i].material &&
                      feq(a->cym[i].diameter, b->cym[i].diameter) && feq(a->cym[i].thickness, b->cym[i].thickness) &&
                      feq(a->cym[i].bell, b->cym[i].bell) && feq(a->cym[i].wash, b->cym[i].wash) &&
                      feq(a->cym[i].strike, b->cym[i].strike), msg);
            }
        }
        snprintf(msg, sizeof msg, "%s: pad %d name", what, i);
        CHECK(strcmp(a->padNames[i], b->padNames[i]) == 0, msg);
    }
}

static void make_rich_patch(PDPatch *p)
{
    pd_patch_init_factory(p, PD_ROCK_KIT);
    strcpy(p->name, "Test \"Kit\" \\ 42");
    p->category = PD_CAT_PERCUSSION;
    p->master = 1.1f;
    p->octave = -1.0f;
    p->ctrl[0] = 0.73f; p->ctrl[1] = 0.31f; p->ctrl[10] = 2.5f; p->ctrl[11] = -3.0f;
    /* pad 0: geometry drum */
    p->slots[0].kind = 16; p->slots[0].freq = 0; p->slots[0].p1 = 0; p->slots[0].p2 = 0;
    p->slots[0].pan = 0.25f; p->slots[0].gain = 1.3f;
    p->geo[0].shape = SHAPE_BOX; p->geo[0].material = MATERIAL_BRASS;
    p->geo[0].width = 42.5f; p->geo[0].height = 33.25f; p->geo[0].depth = 28.0f;
    p->geo[0].wallThickness = 6.5f; p->geo[0].tension = 0.62f; p->geo[0].damping = 0.41f;
    p->geo[0].strikePos = 0.7f; p->geo[0].wires = 0.35f;
    strcpy(p->padNames[0], "Big Box");
    p->ens[0] = 0.45f;
    /* pad 1: physical cymbal */
    p->slots[1].kind = 17; p->slots[1].pan = -0.4f; p->slots[1].gain = 0.8f;
    p->cym[1].profile = CYMBAL_PROFILE_RIDE; p->cym[1].material = CYM_MAT_B8;
    p->cym[1].diameter = 51.0f; p->cym[1].thickness = 1.7f;
    p->cym[1].bell = 0.75f; p->cym[1].wash = 0.25f; p->cym[1].strike = 0.35f;
    /* pad 2: membrane with ensemble */
    p->slots[2].kind = 12; p->slots[2].freq = 185.0f; p->slots[2].p1 = 0.55f; p->slots[2].p2 = 4.0f;
    p->slots[2].pan = 0.1f; p->slots[2].gain = 1.0f; p->ens[2] = 0.9f;
    pd_patch_clean(p);
    pd_patch_seal(p);
}

int main(void)
{
    PDPatch p, q;
    uint8_t bin[PDPATCH_BINARY_SIZE];
    char json[65536];
    int n;

    make_rich_patch(&p);

    /* binary roundtrip */
    n = pd_patch_write_binary(&p, bin, (int)sizeof bin);
    CHECK(n == (int)sizeof bin, "binary size");
    CHECK(pd_patch_read_binary(bin, n, &q) == 0, "binary read");
    compare_patches(&p, &q, "binary");

    /* checksum tamper is rejected */
    bin[200] ^= 0xFF;
    CHECK(pd_patch_read_binary(bin, n, &q) != 0, "binary checksum rejects tamper");

    /* JSON roundtrip */
    n = pd_patch_write_json(&p, json, (int)sizeof json);
    CHECK(n > 0, "json write");
    CHECK(pd_patch_is_json((const uint8_t *)json, n) == 1, "json sniff");
    CHECK(pd_patch_read_json(json, n, &q) == 0, "json read");
    compare_patches(&p, &q, "json");

    /* JSON <-> binary cross-read via read_any */
    CHECK(pd_patch_write_binary(&p, bin, (int)sizeof bin) > 0, "binary rewrite");
    CHECK(pd_patch_read_any(bin, (int)sizeof bin, &q) == 0, "read_any binary");
    compare_patches(&p, &q, "any-binary");
    CHECK(pd_patch_read_any((const uint8_t *)json, n, &q) == 0, "read_any json");

    /* loose editor-style JSON (top-level controls, level/geometry aliases) */
    {
        static const char loose[] =
            "{\"name\":\"Loose\",\"program\":3,\"category\":1,"
            "\"brightness\":0.9,\"master\":1.2,"
            "\"pads\":[{\"kindId\":16,\"freq\":0,\"level\":1.1,"
            "\"geometry\":{\"shapeId\":2,\"materialId\":5,\"width\":40,\"height\":30,\"depth\":25,"
            "\"wall\":7,\"tension\":0.6,\"damping\":0.4,\"strike\":0.5,\"wires\":0.2}}]}";
        CHECK(pd_patch_read_json(loose, (int)strlen(loose), &q) == 0, "loose json read");
        CHECK(q.program == 3 && q.slots[0].kind == 16, "loose json fields");
        CHECK(feq(q.geo[0].width, 40.0f) && feq(q.slots[0].gain, 1.1f), "loose json aliases");
    }

    /* garbage rejected */
    CHECK(pd_patch_read_any((const uint8_t *)"not a patch", 11, &q) != 0, "garbage rejected");
    CHECK(pd_patch_read_json("{broken", 7, &q) != 0, "broken json rejected");

    /* factory patches for every program survive both formats */
    {
        int prog;
        for (prog = 0; prog < pd_engine_program_count(); prog++)
        {
            PDPatch f;
            pd_patch_init_factory(&f, prog);
            n = pd_patch_write_json(&f, json, (int)sizeof json);
            CHECK(n > 0 && pd_patch_read_json(json, n, &q) == 0, "factory json roundtrip");
            CHECK(q.program == prog, "factory program");
            CHECK(pd_patch_write_binary(&f, bin, (int)sizeof bin) > 0, "factory binary");
            CHECK(pd_patch_read_binary(bin, (int)sizeof bin, &q) == 0, "factory binary read");
        }
    }

    /* out-of-range values are cleaned, not fatal */
    {
        pd_patch_init_factory(&p, 0);
        p.ctrl[0] = 5.0f; p.master = -2.0f; p.octave = 7.0f; p.slots[0].kind = 99;
        pd_patch_clean(&p);
        CHECK(p.ctrl[0] == 1.0f && p.master == 0.0f && p.octave == 2.0f && p.slots[0].kind == 0, "clean clamps");
    }

    if (failures) { printf("test_patch: %d failures\n", failures); return 1; }
    printf("test_patch: OK\n");
    return 0;
}
