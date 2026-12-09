/*
 * plugin.c - CPLUG API implementation for Physical Drummer.
 *
 * CPLUG (third_party/cplug) supplies the CLAP and VST3 format wrappers
 * in C; this file implements the plugin side: parameters, processing,
 * state and the editor host callbacks. The GUI backends live in
 * src/gui/ and implement the cplug GUI entry points.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cplug.h"
#include "pd_plugin_internal.h"
#include "pd_instance.h"
#include "pd_params.h"

struct PdPlugin
{
    CplugHostContext *host;
    PdInstance *inst;
    double sample_rate;
    void *gui;                      /* backend GUI handle */
    PdGrabKeyboardFn grab_fn;       /* backend keyboard-focus grabber */
};

/* ---- lifecycle ----------------------------------------------------------- */

void cplug_libraryLoad(void) { }

void cplug_libraryUnload(void) { }

void *cplug_createPlugin(CplugHostContext *ctx)
{
    PdPlugin *p = (PdPlugin *)calloc(1, sizeof *p);
    if (!p) return NULL;
    p->host = ctx;
    p->inst = pd_instance_create();
    if (!p->inst) { free(p); return NULL; }
    p->sample_rate = 48000.0;
    return p;
}

void cplug_destroyPlugin(void *ptr)
{
    PdPlugin *p = (PdPlugin *)ptr;
    if (!p) return;
    pd_instance_destroy(p->inst);
    free(p);
}

PdInstance *pd_plugin_instance(PdPlugin *plugin)
{
    return plugin ? plugin->inst : NULL;
}

/* ---- buses ----------------------------------------------------------------- */

uint32_t cplug_getNumInputBusses(void *ptr) { (void)ptr; return 0; }
uint32_t cplug_getNumOutputBusses(void *ptr) { (void)ptr; return 1; }
uint32_t cplug_getInputBusChannelCount(void *ptr, uint32_t bus_idx) { (void)ptr; (void)bus_idx; return 0; }
uint32_t cplug_getOutputBusChannelCount(void *ptr, uint32_t bus_idx) { (void)ptr; (void)bus_idx; return 2; }

void cplug_getInputBusName(void *ptr, uint32_t idx, char *buf, size_t buflen)
{
    (void)ptr; (void)idx;
    if (buf && buflen) snprintf(buf, buflen, "In");
}

void cplug_getOutputBusName(void *ptr, uint32_t idx, char *buf, size_t buflen)
{
    (void)ptr; (void)idx;
    if (buf && buflen) snprintf(buf, buflen, "Out");
}

/* ---- processing -------------------------------------------------------------- */

uint32_t cplug_getLatencyInSamples(void *ptr) { (void)ptr; return 0; }

uint32_t cplug_getTailInSamples(void *ptr)
{
    PdPlugin *p = (PdPlugin *)ptr;
    double sr = p ? p->sample_rate : 48000.0;
    return (uint32_t)(sr * 3.0);   /* reverb and long cymbal tails */
}

void cplug_setSampleRateAndBlockSize(void *ptr, double sampleRate, uint32_t maxBlockSize)
{
    PdPlugin *p = (PdPlugin *)ptr;
    (void)maxBlockSize;
    if (!p) return;
    p->sample_rate = sampleRate;
    pd_instance_set_sample_rate(p->inst, sampleRate);
}

void cplug_process(void *ptr, CplugProcessContext *ctx)
{
    PdPlugin *p = (PdPlugin *)ptr;
    CplugEvent event;
    uint32_t frame = 0;
    PdMidiEvent meb[256];
    int nmeb = 0;
    float **output;

    if (!p || !ctx) return;

    while (ctx->dequeueEvent(ctx, &event, frame))
    {
        switch (event.type)
        {
        case CPLUG_EVENT_PARAM_CHANGE_UPDATE:
            pd_instance_set_param(p->inst, (int)event.parameter.id, event.parameter.value);
            break;
        case CPLUG_EVENT_MIDI:
            if (nmeb < (int)(sizeof meb / sizeof meb[0]))
            {
                meb[nmeb].frame = frame;
                meb[nmeb].status = event.midi.status;
                meb[nmeb].data1 = event.midi.data1;
                meb[nmeb].data2 = event.midi.data2;
                nmeb++;
            }
            break;
        case CPLUG_EVENT_PROCESS_AUDIO:
            frame = event.processAudio.endFrame;
            break;
        default:
            break;
        }
    }

    output = ctx->getAudioOutput(ctx, 0);
    if (output && output[0] && output[1])
        pd_instance_process(p->inst, output[0], output[1], (int)ctx->numFrames, meb, nmeb);
}

/* ---- parameters ------------------------------------------------------------------ */

uint32_t cplug_getNumParameters(void *ptr)
{
    (void)ptr;
    return (uint32_t)PD_PAR_COUNT;
}

uint32_t cplug_getParameterID(void *ptr, uint32_t paramIndex)
{
    (void)ptr;
    return paramIndex < (uint32_t)PD_PAR_COUNT ? paramIndex : 0;
}

uint32_t cplug_getParameterFlags(void *ptr, uint32_t paramId)
{
    uint32_t flags = CPLUG_FLAG_PARAMETER_IS_AUTOMATABLE;
    (void)ptr;
    if ((int)paramId >= 0 && (int)paramId < PD_PAR_COUNT && pd_param_defs()[paramId].is_integer)
        flags |= CPLUG_FLAG_PARAMETER_IS_INTEGER;
    return flags;
}

void cplug_getParameterRange(void *ptr, uint32_t paramId, double *min, double *max)
{
    (void)ptr;
    if ((int)paramId >= 0 && (int)paramId < PD_PAR_COUNT)
    {
        *min = pd_param_defs()[paramId].min;
        *max = pd_param_defs()[paramId].max;
    }
    else { *min = 0; *max = 1; }
}

void cplug_getParameterName(void *ptr, uint32_t paramId, char *buf, size_t buflen)
{
    (void)ptr;
    if (!buf || !buflen) return;
    if ((int)paramId >= 0 && (int)paramId < PD_PAR_COUNT)
        snprintf(buf, buflen, "%s", pd_param_defs()[paramId].name);
    else
        buf[0] = 0;
}

double cplug_getParameterValue(void *ptr, uint32_t paramId)
{
    PdPlugin *p = (PdPlugin *)ptr;
    if (!p || (int)paramId < 0 || (int)paramId >= PD_PAR_COUNT) return 0.0;
    return pd_instance_get_param(p->inst, (int)paramId);
}

double cplug_getDefaultParameterValue(void *ptr, uint32_t paramId)
{
    (void)ptr;
    if ((int)paramId >= 0 && (int)paramId < PD_PAR_COUNT) return pd_param_defs()[paramId].def;
    return 0.0;
}

void cplug_setParameterValue(void *ptr, uint32_t paramId, double value)
{
    PdPlugin *p = (PdPlugin *)ptr;
    if (!p || (int)paramId < 0 || (int)paramId >= PD_PAR_COUNT) return;
    pd_instance_set_param(p->inst, (int)paramId, value);
}

double cplug_denormaliseParameterValue(void *ptr, uint32_t paramId, double value)
{
    double mn = 0, mx = 1;
    cplug_getParameterRange(ptr, paramId, &mn, &mx);
    if (value < 0) value = 0;
    if (value > 1) value = 1;
    return mn + value * (mx - mn);
}

double cplug_normaliseParameterValue(void *ptr, uint32_t paramId, double value)
{
    double mn = 0, mx = 1;
    cplug_getParameterRange(ptr, paramId, &mn, &mx);
    if (mx <= mn) return 0;
    return (value - mn) / (mx - mn);
}

double cplug_parameterStringToValue(void *ptr, uint32_t paramId, const char *str)
{
    double v;
    (void)ptr;
    if (!str) return 0.0;
    v = strtod(str, NULL);
    if ((int)paramId >= 0 && (int)paramId < PD_PAR_COUNT)
        v = pd_param_clamp((int)paramId, (float)v);
    return v;
}

void cplug_parameterValueToString(void *ptr, uint32_t paramId, char *buf, size_t bufsize, double value)
{
    (void)ptr;
    if (!buf || !bufsize) return;
    if ((int)paramId >= 0 && (int)paramId < PD_PAR_COUNT && pd_param_defs()[paramId].is_integer)
        snprintf(buf, bufsize, "%.0f", value);
    else
        snprintf(buf, bufsize, "%.4g", value);
}

/* ---- state ------------------------------------------------------------------------ */

/* Chunk: "PDR1" u32 count, float params[], u32 json_len, json bytes */
#define PD_STATE_MAGIC "PDR1"

void cplug_saveState(void *userPlugin, const void *stateCtx, cplug_writeProc writeProc)
{
    PdPlugin *p = (PdPlugin *)userPlugin;
    PDPatch patch;
    char *json;
    uint32_t count = (uint32_t)PD_PAR_COUNT;
    uint32_t json_len = 0;
    float params[PD_PAR_COUNT];
    int i;

    if (!p || !writeProc) return;
    for (i = 0; i < PD_PAR_COUNT; i++)
        params[i] = (float)pd_instance_get_param(p->inst, i);

    json = (char *)malloc(65536);
    if (!json) return;
    if (pd_instance_capture_patch(p->inst, &patch) == 0)
    {
        int n = pd_patch_write_json(&patch, json, 65536);
        if (n > 0) json_len = (uint32_t)n;
    }

    writeProc(stateCtx, PD_STATE_MAGIC, 4);
    writeProc(stateCtx, &count, sizeof count);
    writeProc(stateCtx, params, sizeof params);
    writeProc(stateCtx, &json_len, sizeof json_len);
    if (json_len) writeProc(stateCtx, json, json_len);
    free(json);
}

void cplug_loadState(void *userPlugin, const void *stateCtx, cplug_readProc readProc)
{
    PdPlugin *p = (PdPlugin *)userPlugin;
    uint32_t count = 0, json_len = 0;
    float *params;
    char *json = NULL;
    uint8_t *buf;
    size_t cap = 4 + 4 + sizeof(float) * PD_PAR_COUNT + 4 + 65536;
    size_t off = 0;
    int i;

    if (!p || !readProc) return;
    buf = (uint8_t *)malloc(cap);
    if (!buf) return;
    for (;;)
    {
        int64_t want = (int64_t)(cap - off);
        int64_t got;
        if (want <= 0) break;
        got = readProc(stateCtx, buf + off, (size_t)want);
        if (got <= 0) break;
        off += (size_t)got;
        if (got < want) break;
    }
    if (off < 4 + 4 + 4) { free(buf); return; }
    if (memcmp(buf, PD_STATE_MAGIC, 4) != 0) { free(buf); return; }
    memcpy(&count, buf + 4, 4);
    if (count > PD_PAR_COUNT) count = PD_PAR_COUNT;
    params = (float *)(buf + 8);
    if (off < 8 + sizeof(float) * PD_PAR_COUNT + 4) { free(buf); return; }
    memcpy(&json_len, buf + 8 + sizeof(float) * PD_PAR_COUNT, 4);

    /* patch first (slots/names), then the saved parameter values win */
    if (json_len > 0 && off >= 8 + sizeof(float) * PD_PAR_COUNT + 4)
    {
        size_t joff = 8 + sizeof(float) * PD_PAR_COUNT + 4;
        size_t avail = off > joff ? off - joff : 0;
        if (avail >= json_len)
        {
            PDPatch patch;
            json = (char *)malloc((size_t)json_len + 1);
            if (json)
            {
                memcpy(json, buf + joff, json_len);
                json[json_len] = 0;
                if (pd_patch_read_json(json, (int)json_len, &patch) == 0)
                    pd_instance_apply_patch(p->inst, &patch);
                free(json);
            }
        }
    }
    for (i = 0; i < (int)count; i++)
        pd_instance_set_param(p->inst, i, params[i]);

    free(buf);
    (void)json_len;
}

/* ---- editor host callbacks ---------------------------------------------------------- */

static void pd_gui_set_param(void *ud, int id, float value)
{
    PdPlugin *p = (PdPlugin *)ud;
    if (!p) return;
    pd_instance_set_param(p->inst, id, value);
    if (p->host && p->host->sendParamEvent)
    {
        CplugEvent ev;
        memset(&ev, 0, sizeof ev);
        ev.type = CPLUG_EVENT_PARAM_CHANGE_UPDATE;
        ev.parameter.id = (uint32_t)id;
        ev.parameter.value = value;
        p->host->sendParamEvent(p->host, &ev);
    }
}

static void pd_gui_push_note(void *ud, int note, int velocity)
{
    PdPlugin *p = (PdPlugin *)ud;
    if (p) pd_instance_push_note(p->inst, note, velocity);
}

static void pd_gui_all_notes_off(void *ud)
{
    PdPlugin *p = (PdPlugin *)ud;
    if (p) pd_instance_all_notes_off(p->inst);
}

typedef void (*PdGrabKeyboardFn)(void *gui, int grab);
static void pd_gui_grab_keyboard(void *ud, int grab)
{
    PdPlugin *p = (PdPlugin *)ud;
    if (!p || !p->gui || !p->grab_fn) return;
    p->grab_fn(p->gui, grab);
}

void pd_plugin_set_gui(PdPlugin *plugin, void *gui, PdGrabKeyboardFn grab_fn)
{
    if (!plugin) return;
    plugin->gui = gui;
    plugin->grab_fn = grab_fn;
}

void *pd_plugin_get_gui(PdPlugin *plugin)
{
    return plugin ? plugin->gui : NULL;
}

PdEditorHost pd_plugin_editor_host(PdPlugin *plugin)
{
    PdEditorHost h;
    memset(&h, 0, sizeof h);
    h.set_param = pd_gui_set_param;
    h.push_note = pd_gui_push_note;
    h.all_notes_off = pd_gui_all_notes_off;
    h.grab_keyboard = pd_gui_grab_keyboard;
    h.ud = plugin;
    return h;
}
