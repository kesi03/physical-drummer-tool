/*
 * test_clap_host - loads the built .clap with a minimal in-process host:
 * factory/descriptor, audio ports, parameters, note processing and a
 * state save/load roundtrip. Usage: test_clap_host <path-to-.clap>
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <clap/clap.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

static int failures;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s (line %d)\n", msg, __LINE__); failures++; } } while (0)

#ifdef _WIN32
typedef HMODULE lib_t;
#define lib_load(p) LoadLibraryA(p)
#define lib_sym(h, n) (void *)GetProcAddress(h, n)
#define lib_unload(h) FreeLibrary(h)
#else
typedef void *lib_t;
#define lib_load(p) dlopen(p, RTLD_NOW | RTLD_LOCAL)
#define lib_sym(h, n) dlsym(h, n)
#define lib_unload(h) dlclose(h)
#endif

typedef struct MemStream
{
    uint8_t *data;
    size_t len, cap, pos;
} MemStream;

static int64_t mem_write(const clap_ostream_t *stream, const void *buf, uint64_t size_)
{
    MemStream *m = (MemStream *)stream->ctx;
    size_t size = (size_t)size_;
    if (m->len + size > m->cap)
    {
        size_t nc = (m->len + size) * 2 + 64;
        uint8_t *nb = (uint8_t *)realloc(m->data, nc);
        if (!nb) return -1;
        m->data = nb;
        m->cap = nc;
    }
    memcpy(m->data + m->len, buf, size);
    m->len += size;
    return (int64_t)size;
}

static int64_t mem_read(const clap_istream_t *stream, void *buf, uint64_t size_)
{
    MemStream *m = (MemStream *)stream->ctx;
    size_t avail, n;
    size_t size = (size_t)size_;
    if (m->pos >= m->len) return 0;
    avail = m->len - m->pos;
    n = size < avail ? size : avail;
    memcpy(buf, m->data + m->pos, n);
    m->pos += n;
    return (int64_t)n;
}

static const void *test_host_get_extension(const clap_host_t *host, const char *id)
{
    (void)host; (void)id;
    return NULL;
}

static void test_host_noop(const clap_host_t *host) { (void)host; }

static float peak_of(const float *b, int n)
{
    float pk = 0.0f;
    int i;
    for (i = 0; i < n; i++)
    {
        float a = fabsf(b[i]);
        if (a > pk) pk = a;
    }
    return pk;
}

static uint32_t test_ev_size(const clap_input_events_t *list)
{
    (void)list;
    return 1;
}

static const clap_event_header_t *test_ev_get(const clap_input_events_t *list, uint32_t index)
{
    const clap_event_note_t *ev = (const clap_event_note_t *)list->ctx;
    return index == 0 ? &ev->header : NULL;
}

static bool test_ev_try_push(const clap_output_events_t *list, const clap_event_header_t *event)
{
    (void)list; (void)event;
    return true;
}

static float run_note(const clap_plugin_t *plugin, int note)
{
    enum { FRAMES = 2048 };
    static float ch0[FRAMES], ch1[FRAMES];
    clap_audio_buffer_t out_port;
    clap_event_note_t note_ev;
    clap_input_events_t in_events;
    clap_output_events_t out_events;
    clap_process_t proc;
    float *channels[2];
    int i;

    memset(ch0, 0, sizeof ch0);
    memset(ch1, 0, sizeof ch1);
    channels[0] = ch0;
    channels[1] = ch1;
    memset(&out_port, 0, sizeof out_port);
    out_port.data32 = channels;
    out_port.data64 = NULL;
    out_port.channel_count = 2;
    out_port.latency = 0;
    out_port.constant_mask = 0;

    memset(&note_ev, 0, sizeof note_ev);
    note_ev.header.time = 0;
    note_ev.header.type = CLAP_EVENT_NOTE_ON;
    note_ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    note_ev.header.flags = 0;
    note_ev.note_id = -1;
    note_ev.port_index = 0;
    note_ev.channel = 0;
    note_ev.key = (int16_t)note;
    note_ev.velocity = 110.0 / 127.0;

    memset(&in_events, 0, sizeof in_events);
    in_events.ctx = &note_ev;
    in_events.size = test_ev_size;
    in_events.get = test_ev_get;
    memset(&out_events, 0, sizeof out_events);
    out_events.try_push = test_ev_try_push;

    memset(&proc, 0, sizeof proc);
    proc.steady_time = 0;
    proc.frames_count = FRAMES;
    proc.transport = NULL;
    proc.audio_inputs = NULL;
    proc.audio_inputs_count = 0;
    proc.audio_outputs = &out_port;
    proc.audio_outputs_count = 1;
    proc.in_events = &in_events;
    proc.out_events = &out_events;

    CHECK(plugin->process(plugin, &proc) == CLAP_PROCESS_CONTINUE, "process continues");

    {
        float pk = 0.0f;
        for (i = 0; i < FRAMES; i++)
        {
            float a = fabsf(ch0[i]);
            if (a > pk) pk = a;
        }
        return pk;
    }
}

int main(int argc, char **argv)
{
    lib_t lib;
    const clap_plugin_entry_t *entry;
    const clap_plugin_factory_t *factory;
    clap_host_t host;
    const clap_plugin_descriptor_t *desc;
    const clap_plugin_t *plugin;
    const clap_plugin_audio_ports_t *ports;
    const clap_plugin_params_t *params;
    const clap_plugin_state_t *state;
    MemStream saves = { 0 };
    clap_ostream_t ostream;
    const char *path;

    if (argc < 2) { printf("usage: test_clap_host <plugin.clap>\n"); return 1; }
    path = argv[1];

    lib = lib_load(path);
#ifndef _WIN32
    if (!lib) printf("dlopen error: %s\n", dlerror());
#endif
    CHECK(lib != NULL, "dlopen .clap");
    if (!lib) return 1;
    entry = (const clap_plugin_entry_t *)lib_sym(lib, "clap_entry");
    CHECK(entry != NULL, "clap_entry symbol");
    if (!entry) return 1;
    CHECK(entry->clap_version.major == 1, "clap entry major 1");
    CHECK(entry->init("test"), "entry init");

    factory = (const clap_plugin_factory_t *)entry->get_factory(CLAP_PLUGIN_FACTORY_ID);
    CHECK(factory != NULL, "plugin factory");
    if (!factory) return 1;
    CHECK(factory->get_plugin_count(factory) >= 1, "factory has a plugin");

    desc = factory->get_plugin_descriptor(factory, 0);
    CHECK(desc != NULL, "descriptor");
    if (!desc) return 1;
    printf("plugin: %s (%s) id=%s\n", desc->name, desc->vendor, desc->id);
    CHECK(strstr(desc->id, "physical-drummer") != NULL, "descriptor id");

    memset(&host, 0, sizeof host);
    host.clap_version = (clap_version_t)CLAP_VERSION_INIT;
    host.name = "pdtool-test-host";
    host.vendor = "fm-vibe";
    host.url = "";
    host.version = "1.0";
    host.get_extension = test_host_get_extension;
    host.request_restart = test_host_noop;
    host.request_process = test_host_noop;
    host.request_callback = test_host_noop;

    plugin = factory->create_plugin(factory, &host, desc->id);
    CHECK(plugin != NULL, "create_plugin");
    if (!plugin) return 1;
    CHECK(plugin->init(plugin), "plugin init");

    ports = (const clap_plugin_audio_ports_t *)plugin->get_extension(plugin, CLAP_EXT_AUDIO_PORTS);
    CHECK(ports != NULL, "audio ports ext");
    if (ports)
    {
        clap_audio_port_info_t info;
        printf("audio ports: in=%u out=%u\n", ports->count(plugin, true), ports->count(plugin, false));
        CHECK(ports->count(plugin, true) == 0, "no audio inputs (generator)");
        CHECK(ports->count(plugin, false) == 1, "one audio output");
        if (ports->count(plugin, false) == 1 && ports->get(plugin, 0, false, &info))
            CHECK(info.channel_count == 2, "stereo output");
    }

    params = (const clap_plugin_params_t *)plugin->get_extension(plugin, CLAP_EXT_PARAMS);
    CHECK(params != NULL, "params ext");
    if (params)
    {
        clap_param_info_t pi;
        uint32_t n = params->count(plugin);
        printf("parameters: %u\n", n);
        CHECK(n >= 40, "parameter count");
        if (n > 0 && params->get_info(plugin, 0, &pi))
            CHECK(pi.id == 0, "first param id is program (0)");
    }

    CHECK(plugin->activate(plugin, 48000.0, 64, 2048), "activate");
    CHECK(plugin->start_processing(plugin), "start_processing");

    {
        float pk = run_note(plugin, 36);   /* GM kick */
        printf("GM kick peak: %.3f\n", pk);
        CHECK(pk > 0.02f, "GM kick sounds through CLAP");
        pk = run_note(plugin, 84);         /* pad 1 */
        CHECK(pk > 0.02f, "pad note sounds through CLAP");
    }

    /* state save -> fresh instance -> load -> still sounds */
    state = (const clap_plugin_state_t *)plugin->get_extension(plugin, CLAP_EXT_STATE);
    CHECK(state != NULL, "state ext");
    if (state)
    {
        const clap_plugin_t *plugin2;
        MemStream load = { 0 };
        clap_istream_t istream;
        memset(&ostream, 0, sizeof ostream);
        ostream.ctx = &saves;
        ostream.write = mem_write;
        CHECK(state->save(plugin, &ostream), "state save");
        CHECK(saves.len > 100, "state has content");
        CHECK(saves.len >= 4 && memcmp(saves.data, "PDR1", 4) == 0, "state magic");

        plugin2 = factory->create_plugin(factory, &host, desc->id);
        CHECK(plugin2 != NULL, "create second instance");
        if (plugin2)
        {
            float pk;
            CHECK(plugin2->init(plugin2), "init second");
            CHECK(plugin2->activate(plugin2, 48000.0, 64, 2048), "activate second");
            CHECK(plugin2->start_processing(plugin2), "start second");
            load.data = saves.data;
            load.len = saves.len;
            load.cap = saves.cap;
            load.pos = 0;
            memset(&istream, 0, sizeof istream);
            istream.ctx = &load;
            istream.read = mem_read;
            CHECK(state->load(plugin2, &istream), "state load");
            pk = run_note(plugin2, 36);
            CHECK(pk > 0.02f, "restored instance sounds");
            plugin2->stop_processing(plugin2);
            plugin2->deactivate(plugin2);
            plugin2->destroy(plugin2);
            /* load stream borrowed saves.data; do not free through it */
        }
    }

    plugin->stop_processing(plugin);
    plugin->deactivate(plugin);
    plugin->destroy(plugin);
    free(saves.data);
    entry->deinit();
    lib_unload(lib);

    if (failures) { printf("test_clap_host: %d failures\n", failures); return 1; }
    printf("test_clap_host: OK\n");
    return 0;
}
