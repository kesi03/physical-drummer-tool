/*
 * test_vst3_host - loads the built VST3 binary with a minimal host:
 * GetPluginFactory, class info, component + controller creation,
 * bus counts. Usage: test_vst3_host <path-to-vst3-binary>
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vst3_c_api.h>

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

typedef const void *(*VST3FactoryProc)(void);

static Steinberg_tresult qi(void *unk, const Steinberg_TUID iid, void **out)
{
    Steinberg_FUnknown *u = (Steinberg_FUnknown *)unk;
    return u->lpVtbl->queryInterface(unk, iid, out);
}

static void rel(void *unk)
{
    if (!unk) return;
    ((Steinberg_FUnknown *)unk)->lpVtbl->release(unk);
}

int main(int argc, char **argv)
{
    lib_t lib;
    VST3FactoryProc get_factory;
    const void *factory_unk;
    Steinberg_IPluginFactory *factory = NULL;
    Steinberg_IPluginFactory2 *factory2 = NULL;
    struct Steinberg_PClassInfo2 info2;
    struct Steinberg_PFactoryInfo finfo;
    void *component = NULL;
    Steinberg_Vst_IComponent *comp = NULL;
    Steinberg_Vst_IEditController *ctrl = NULL;
    Steinberg_Vst_IAudioProcessor *proc = NULL;
    const char *path;

    if (argc < 2) { printf("usage: test_vst3_host <plugin.vst3 binary>\n"); return 1; }
    path = argv[1];

    lib = lib_load(path);
#ifndef _WIN32
    if (!lib) printf("dlopen error: %s\n", dlerror());
#endif
    CHECK(lib != NULL, "dlopen .vst3 binary");
    if (!lib) return 1;
    get_factory = (VST3FactoryProc)lib_sym(lib, "GetPluginFactory");
    CHECK(get_factory != NULL, "GetPluginFactory symbol");
    if (!get_factory) return 1;

    factory_unk = get_factory();
    CHECK(factory_unk != NULL, "GetPluginFactory returns factory");
    if (!factory_unk) return 1;

    CHECK(qi((void *)factory_unk, Steinberg_IPluginFactory_iid, (void **)&factory) == Steinberg_kResultOk && factory != NULL,
          "query IPluginFactory");
    if (!factory) return 1;

    memset(&finfo, 0, sizeof finfo);
    CHECK(factory->lpVtbl->getFactoryInfo(factory, &finfo) == Steinberg_kResultOk, "getFactoryInfo");
    printf("factory vendor: %s url: %s\n", finfo.vendor, finfo.url);

    CHECK(factory->lpVtbl->countClasses(factory) == 1, "one class");

    if (qi(factory, Steinberg_IPluginFactory2_iid, (void **)&factory2) == Steinberg_kResultOk && factory2)
    {
        memset(&info2, 0, sizeof info2);
        CHECK(factory2->lpVtbl->getClassInfo2(factory2, 0, &info2) == Steinberg_kResultOk, "getClassInfo2");
        printf("class: %s / %s (%s) subs=%s sdk=%s\n", info2.category, info2.name, info2.vendor,
               info2.subCategories, info2.sdkVersion);
        CHECK(strcmp(info2.category, "Audio Module Class") == 0, "category is Audio Module Class");
        CHECK(strstr(info2.name, "Physical Drummer") != NULL, "class name");
        CHECK(strstr(info2.subCategories, "Instrument") != NULL, "Instrument subcategory");
    }
    else
    {
        struct Steinberg_PClassInfo info;
        memset(&info, 0, sizeof info);
        CHECK(factory->lpVtbl->getClassInfo(factory, 0, &info) == Steinberg_kResultOk, "getClassInfo");
        memcpy(info2.cid, info.cid, 16);
    }

    CHECK(factory->lpVtbl->createInstance(factory, (Steinberg_FIDString)info2.cid,
                                          (Steinberg_FIDString)Steinberg_Vst_IComponent_iid,
                                          &component) == Steinberg_kResultOk && component != NULL,
          "createInstance component");
    if (component)
    {
        comp = (Steinberg_Vst_IComponent *)component;
        CHECK(comp->lpVtbl->initialize(comp, NULL) == Steinberg_kResultOk, "component initialize");
        /* MediaType kAudio = 0, BusDirection kInput = 0 / kOutput = 1 */
        CHECK(comp->lpVtbl->getBusCount(comp, (Steinberg_Vst_MediaType)0, (Steinberg_Vst_BusDirection)0) == 0,
              "no input buses");
        CHECK(comp->lpVtbl->getBusCount(comp, (Steinberg_Vst_MediaType)0, (Steinberg_Vst_BusDirection)1) == 1,
              "one output bus");
        CHECK(qi(component, Steinberg_Vst_IAudioProcessor_iid, (void **)&proc) == Steinberg_kResultOk && proc != NULL,
              "query IAudioProcessor");
        CHECK(qi(component, Steinberg_Vst_IEditController_iid, (void **)&ctrl) == Steinberg_kResultOk && ctrl != NULL,
              "query IEditController");
        if (ctrl)
        {
            Steinberg_int32 n = ctrl->lpVtbl->getParameterCount(ctrl);
            printf("controller parameters: %d\n", (int)n);
            CHECK(n >= 40, "controller parameter count");
        }
        rel(proc);
        rel(ctrl);
        comp->lpVtbl->terminate(comp);
        rel(component);
    }

    rel(factory2);
    rel(factory);
    rel((void *)factory_unk);
    lib_unload(lib);

    if (failures) { printf("test_vst3_host: %d failures\n", failures); return 1; }
    printf("test_vst3_host: OK\n");
    return 0;
}
