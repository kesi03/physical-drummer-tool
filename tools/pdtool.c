/* pdtool - command line Physical Drummer patch utility.
 *
 *   pdtool factory <programIndex|name> <out.pd> [--binary]
 *   pdtool info <file.pd>
 *   pdtool validate <file.pd>
 *   pdtool convert <in.pd> <out.pd> [--binary|--json]
 *   pdtool render <in.pd> <out.wav>
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pd_patch.h"
#include "pd_instance.h"
#include "pd_engine.h"

static int want_binary(int argc, char **argv)
{
    int i;
    for (i = 0; i < argc; i++)
        if (strcmp(argv[i], "--binary") == 0) return 1;
    return 0;
}

static int want_json(int argc, char **argv)
{
    int i;
    for (i = 0; i < argc; i++)
        if (strcmp(argv[i], "--json") == 0) return 1;
    return 0;
}

static const char *kind_short(int kind)
{
    return pd_engine_kind_name(kind);
}

static int cmd_info(const char *path)
{
    PDPatch p;
    int is_json = pd_patch_file_is_json(path);
    int i, designed = 0;
    if (pd_patch_read_file(path, &p) != 0)
    {
        fprintf(stderr, "pdtool: cannot read patch '%s'\n", path);
        return 1;
    }
    for (i = 0; i < PD_PATCH_SLOTS; i++) if (p.slots[i].kind) designed++;
    printf("file:      %s (%s .pd)\n", path, is_json == 1 ? "JSON" : "binary");
    printf("name:      %s\n", p.name);
    printf("program:   %d (%s)\n", (int)p.program, pd_engine_program_name((int)p.program));
    printf("category:  %d (%s)\n", (int)p.category, pd_patch_category_name((int)p.category));
    printf("master:    %.3f  octave: %.0f\n", (double)p.master, (double)p.octave);
    printf("controls:  bright %.2f decay %.2f hard %.2f body %.2f body_q %.2f metal %.2f hum %.2f rev %.2f space %.2f width %.2f tune %.1f transp %.1f\n",
           (double)p.ctrl[0], (double)p.ctrl[1], (double)p.ctrl[2], (double)p.ctrl[3],
           (double)p.ctrl[4], (double)p.ctrl[5], (double)p.ctrl[6], (double)p.ctrl[7],
           (double)p.ctrl[8], (double)p.ctrl[9], (double)p.ctrl[10], (double)p.ctrl[11]);
    printf("pads:      %d designed of %d\n", designed, PD_PATCH_SLOTS);
    for (i = 0; i < PD_PATCH_SLOTS; i++)
    {
        if (!p.slots[i].kind && !p.padNames[i][0]) continue;
        printf("  pad %2d:  %-16s kind=%d (%s) freq=%.1f p1=%.3g p2=%.3g pan=%.2f gain=%.2f ens=%.2f %s\n",
               i + 1, p.padNames[i], p.slots[i].kind, kind_short(p.slots[i].kind),
               (double)p.slots[i].freq, (double)p.slots[i].p1, (double)p.slots[i].p2,
               (double)p.slots[i].pan, (double)p.slots[i].gain, (double)p.ens[i],
               p.slots[i].kind == 16 ? "(geometry)" : (p.slots[i].kind == 17 ? "(cymbal)" : ""));
    }
    return 0;
}

static int cmd_factory(const char *prog_arg, const char *out_path, int binary)
{
    PDPatch p;
    int prog = -1, i;
    if (sscanf(prog_arg, "%d", &prog) != 1 || prog < 0 || prog >= pd_engine_program_count())
    {
        prog = -1;
        for (i = 0; i < pd_engine_program_count(); i++)
            if (strcmp(prog_arg, pd_engine_program_name(i)) == 0) prog = i;
    }
    if (prog < 0)
    {
        fprintf(stderr, "pdtool: unknown program '%s' (0..%d or a program name)\n",
                prog_arg, pd_engine_program_count() - 1);
        return 1;
    }
    pd_patch_init_factory(&p, prog);
    if (pd_patch_write_file(out_path, &p, !binary) != 0)
    {
        fprintf(stderr, "pdtool: cannot write '%s'\n", out_path);
        return 1;
    }
    printf("wrote %s factory patch to %s\n", pd_engine_program_name(prog), out_path);
    return 0;
}

static int cmd_convert(const char *in_path, const char *out_path, int argc, char **argv)
{
    PDPatch p;
    int to_binary;
    if (pd_patch_read_file(in_path, &p) != 0)
    {
        fprintf(stderr, "pdtool: cannot read patch '%s'\n", in_path);
        return 1;
    }
    if (want_binary(argc, argv)) to_binary = 1;
    else if (want_json(argc, argv)) to_binary = 0;
    else to_binary = pd_patch_file_is_json(in_path) == 1 ? 1 : 0;   /* flip */
    if (pd_patch_write_file(out_path, &p, !to_binary) != 0)
    {
        fprintf(stderr, "pdtool: cannot write '%s'\n", out_path);
        return 1;
    }
    printf("converted '%s' to %s (.pd %s)\n", in_path, out_path, to_binary ? "binary" : "JSON");
    return 0;
}

static int write_u32le(FILE *f, uint32_t v)
{
    uint8_t b[4];
    b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); b[2] = (uint8_t)(v >> 16); b[3] = (uint8_t)(v >> 24);
    return fwrite(b, 1, 4, f) == 4 ? 0 : -1;
}

static int write_u16le(FILE *f, uint16_t v)
{
    uint8_t b[2];
    b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8);
    return fwrite(b, 1, 2, f) == 2 ? 0 : -1;
}

static int cmd_render(const char *in_path, const char *out_path)
{
    PDPatch p;
    PdInstance *inst;
    FILE *f;
    const int sr = 44100;
    const int total = sr * 3;
    static const int hits[][2] = {   /* {sample, GM/pad note} at 100 bpm-ish pattern */
        { 0, 84 }, { 6615, 87 }, { 13230, 85 }, { 19845, 42 },
        { 26460, 86 }, { 33075, 84 }, { 39690, 38 }, { 46305, 84 },
        { 52920, 88 }, { 59535, 36 }, { 66150, 85 }, { 72765, 90 },
        { 79380, 42 }, { 85995, 51 }, { 92610, 84 }, { 102060, 99 }
    };
    const int n_hits = (int)(sizeof hits / sizeof hits[0]);
    float *out = (float *)malloc(sizeof(float) * 2u * (size_t)total);
    int i, hi = 0;
    uint32_t data_bytes;

    if (pd_patch_read_file(in_path, &p) != 0)
    {
        fprintf(stderr, "pdtool: cannot read patch '%s'\n", in_path);
        return 1;
    }
    inst = pd_instance_create();
    if (!inst) return 1;
    pd_instance_set_sample_rate(inst, sr);
    pd_instance_apply_patch(inst, &p);

    /* render in blocks, firing hits */
    {
        const int block = 512;
        int pos = 0;
        while (pos < total)
        {
            int n = total - pos < block ? total - pos : block;
            PdMidiEvent ev[8];
            int nev = 0;
            float *l = out + (size_t)pos * 2;
            float *r = out + (size_t)pos * 2 + 1;
            /* deinterleave into process buffers via temp arrays */
            static float bl[512], br[512];
            while (hi < n_hits && hits[hi][0] < pos + n && nev < 8)
            {
                ev[nev].frame = (uint32_t)(hits[hi][0] - pos);
                ev[nev].status = 0x90;
                ev[nev].data1 = (uint8_t)hits[hi][1];
                ev[nev].data2 = 110;
                nev++;
                hi++;
            }
            /* note offs for previous hits are unnecessary for drums */
            pd_instance_process(inst, bl, br, n, ev, nev);
            for (i = 0; i < n; i++) { l[i * 2] = bl[i]; l[i * 2 + 1] = br[i]; }
            pos += n;
        }
    }
    pd_instance_destroy(inst);

    f = fopen(out_path, "wb");
    if (!f) { free(out); fprintf(stderr, "pdtool: cannot write '%s'\n", out_path); return 1; }
    data_bytes = (uint32_t)total * 4u;
    fputs("RIFF", f); write_u32le(f, 36 + data_bytes); fputs("WAVE", f);
    fputs("fmt ", f); write_u32le(f, 16);
    write_u16le(f, 1); write_u16le(f, 2);
    write_u32le(f, (uint32_t)sr); write_u32le(f, (uint32_t)sr * 4u);
    write_u16le(f, 4); write_u16le(f, 16);
    fputs("data", f); write_u32le(f, data_bytes);
    for (i = 0; i < total * 2; i++)
    {
        float x = out[i];
        int v = (int)(x * 32767.0f + (x >= 0 ? 0.5f : -0.5f));
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        write_u16le(f, (uint16_t)(int16_t)v);
    }
    fclose(f);
    free(out);
    printf("rendered '%s' to %s (3.0 s, 44100 Hz)\n", in_path, out_path);
    return 0;
}

static void usage(void)
{
    fprintf(stderr,
        "pdtool - Physical Drummer patch utility\n"
        "  pdtool factory <programIndex|name> <out.pd> [--binary]\n"
        "  pdtool info <file.pd>\n"
        "  pdtool validate <file.pd>\n"
        "  pdtool convert <in.pd> <out.pd> [--binary|--json]\n"
        "  pdtool render <in.pd> <out.wav>\n");
}

int main(int argc, char **argv)
{
    if (argc < 2) { usage(); return 1; }
    if (strcmp(argv[1], "info") == 0 && argc == 3) return cmd_info(argv[2]);
    if (strcmp(argv[1], "validate") == 0 && argc == 3)
    {
        PDPatch p;
        if (pd_patch_read_file(argv[2], &p) != 0)
        {
            fprintf(stderr, "pdtool: '%s' is not a valid Physical Drummer patch\n", argv[2]);
            return 1;
        }
        printf("%s: OK (%s, %s)\n", argv[2], p.name, pd_patch_file_is_json(argv[2]) == 1 ? "JSON" : "binary");
        return 0;
    }
    if (strcmp(argv[1], "factory") == 0 && argc >= 4) return cmd_factory(argv[2], argv[3], want_binary(argc, argv));
    if (strcmp(argv[1], "convert") == 0 && argc >= 4) return cmd_convert(argv[2], argv[3], argc, argv);
    if (strcmp(argv[1], "render") == 0 && argc == 4) return cmd_render(argv[2], argv[3]);
    usage();
    return 1;
}
