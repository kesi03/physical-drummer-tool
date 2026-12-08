#ifndef PD_PARAMS_H
#define PD_PARAMS_H

/*
 * pd_params.h - the plugin parameter table.
 *
 * Ids, ranges and defaults mirror the firmware's PARAMS (main.c) so a
 * patch means the same thing on the device generic editor and here.
 * Order is forever: hosts hang automation on these ids.
 */

enum
{
    PD_PAR_PROGRAM = 0, PD_PAR_MASTER,
    PD_PAR_BRIGHTNESS, PD_PAR_DECAY, PD_PAR_HARDNESS, PD_PAR_METALLIC,
    PD_PAR_BODY, PD_PAR_BODY_Q, PD_PAR_HUMANIZE, PD_PAR_TUNE,
    PD_PAR_REVERB, PD_PAR_SPACE, PD_PAR_WIDTH,
    PD_PAR_OCTAVE, PD_PAR_TRANSPOSE,
    PD_PAR_DZ_PROG, PD_PAR_DZ_PAD, PD_PAR_DZ_KIND, PD_PAR_DZ_FREQ, PD_PAR_DZ_P1, PD_PAR_DZ_P2, PD_PAR_DZ_PAN, PD_PAR_DZ_LEVEL, PD_PAR_DZ_COMMIT,
    PD_PAR_DZ_W, PD_PAR_DZ_H, PD_PAR_DZ_D, PD_PAR_DZ_WALL, PD_PAR_DZ_TENSION, PD_PAR_DZ_DAMP, PD_PAR_DZ_STRIKE, PD_PAR_DZ_MATERIAL, PD_PAR_DZ_SHAPE,
    PD_PAR_DZ_WIRES,
    PD_PAR_DZ_CYM_PROFILE, PD_PAR_DZ_CYM_MATERIAL, PD_PAR_DZ_CYM_DIAM, PD_PAR_DZ_CYM_THICK,
    PD_PAR_DZ_CYM_BELL, PD_PAR_DZ_CYM_WASH, PD_PAR_DZ_CYM_STRIKE,
    PD_PAR_DZ_ENS,
    PD_PAR_COUNT
};

typedef struct
{
    const char *id;        /* stable machine id (host automation) */
    const char *name;      /* display name */
    float min, max, def;
    const char *unit;
    int is_integer;
} PdParamDef;

const PdParamDef *pd_param_defs(void);
int pd_param_count(void);
int pd_param_find(const char *id);   /* -1 when unknown */
float pd_param_clamp(int id, float value);

#endif
