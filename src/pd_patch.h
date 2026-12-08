#ifndef PD_PATCH_H
#define PD_PATCH_H

/*
 * pd_patch.h - Physical Drummer patch data and .pd file formats.
 *
 * A PDPatch is the plain-data mirror of the firmware's patch (see
 * apps/physical-drummer/firmware/physical-drummer/patch_manager.h).
 * The struct layout is byte-identical to the firmware's, so a binary
 * .pd file written here loads on the device and vice versa.
 *
 * Two file spellings share the .pd extension:
 *   - JSON (format "physical-drummer-preset", formatVersion 1): the
 *     human-editable form the firmware Editor produces and accepts.
 *   - Binary (PDPatch, version PD_PATCH_VERSION): the form stored in
 *     the device's patches/user_NNN.pd files and in its media folder.
 * pd_patch_read_any() sniffs which one a buffer is.
 */

#include <stddef.h>
#include <stdint.h>

#include "dsp/pd_geometry.h"
#include "dsp/physical_drummer.h"

#define PD_PATCH_MAGIC   0x50445044u
#define PD_PATCH_VERSION 4
#define PD_PATCH_NAME_MAX 48
#define PD_PAD_NAME_MAX  24
#define PD_PATCH_SLOTS   16

#define PD_JSON_FORMAT         "physical-drummer-preset"
#define PD_JSON_FORMAT_VERSION 1

enum
{
    PD_CAT_DRUMS = 0,
    PD_CAT_PERCUSSION,
    PD_CAT_KEYS,
    PD_CAT_COUNT
};

typedef struct
{
    uint8_t kind;                      /* PDKind; 0 = factory pad */
    float freq, p1, p2, pan, gain;
} PDStoredInstr;

typedef struct
{
    uint32_t magic;
    uint32_t version;
    uint8_t  uuid[16];
    char     name[PD_PATCH_NAME_MAX];
    int32_t  program;
    float    ctrl[12];                 /* brightness decay hardness body body_q
                                          metallic humanize reverb space width
                                          tune transpose */
    float    master;
    float    octave;
    PDStoredInstr   slots[PD_PATCH_SLOTS];
    PDGeometry      geo[PD_PATCH_SLOTS];
    PDCymGeometry   cym[PD_PATCH_SLOTS];
    int32_t  category;
    char     padNames[PD_PATCH_SLOTS][PD_PAD_NAME_MAX];
    float    ens[PD_PATCH_SLOTS];
    uint32_t checksum;
} PDPatch;

#define PDPATCH_BINARY_SIZE 2060

/* Compile-time layout proof against the firmware file format. */
typedef char pd_patch_layout_check[
    (sizeof(PDPatch) == PDPATCH_BINARY_SIZE &&
     offsetof(PDPatch, name) == 24 &&
     offsetof(PDPatch, program) == 72 &&
     offsetof(PDPatch, ctrl) == 76 &&
     offsetof(PDPatch, master) == 124 &&
     offsetof(PDPatch, slots) == 132 &&
     offsetof(PDPatch, geo) == 516 &&
     offsetof(PDPatch, cym) == 1156 &&
     offsetof(PDPatch, category) == 1604 &&
     offsetof(PDPatch, padNames) == 1608 &&
     offsetof(PDPatch, ens) == 1992 &&
     offsetof(PDPatch, checksum) == 2056) ? 1 : -1];

/* Factory patch for a program (its PD_DEFAULTS controls, no designs). */
void pd_patch_init_factory(PDPatch *p, int program);
int  pd_patch_factory_category(int program);
const char *pd_patch_category_name(int category);

/* Names, mirroring patch_manager.c (printable except '|' and ';'). */
void pd_patch_sanitize_name(char *dst, int max, const char *src, const char *fallback);

/* Force every field into the range the firmware engine accepts.
   Applied to anything read from a file, exactly like the firmware. */
void pd_patch_clean(PDPatch *p);

/* FNV-1a checksum over the whole patch (firmware algorithm, byte for byte). */
uint32_t pd_patch_checksum(const PDPatch *p);
int      pd_patch_seal(PDPatch *p);    /* stamps magic/version/checksum */
void     pd_patch_make_uuid(PDPatch *p, uint32_t seed);

/* Binary .pd */
int pd_patch_write_binary(const PDPatch *p, uint8_t *buf, int buf_size);
int pd_patch_read_binary(const uint8_t *data, int len, PDPatch *out);

/* JSON .pd */
int pd_patch_write_json(const PDPatch *p, char *buf, int buf_size);
int pd_patch_read_json(const char *text, int len, PDPatch *out);

/* Either spelling, sniffed from the content. */
int pd_patch_is_json(const uint8_t *data, int len);
int pd_patch_read_any(const uint8_t *data, int len, PDPatch *out);

/* Files. _read_file sniffs; _write_file takes json != 0 for JSON. */
int pd_patch_write_file(const char *path, const PDPatch *p, int json);
int pd_patch_read_file(const char *path, PDPatch *out);
int pd_patch_file_is_json(const char *path);   /* 1 json, 0 binary, -1 error */

#endif
