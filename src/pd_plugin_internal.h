#ifndef PD_PLUGIN_INTERNAL_H
#define PD_PLUGIN_INTERNAL_H

/* Shared between plugin.c (CPLUG DSP side) and the GUI backends in
   src/gui/. The backends implement the cplug GUI entry points and use
   these helpers to reach the instance and editor host callbacks. */

#include "pd_instance.h"
#include "pd_editor.h"

typedef struct PdPlugin PdPlugin;

PdInstance *pd_plugin_instance(PdPlugin *plugin);
PdEditorHost pd_plugin_editor_host(PdPlugin *plugin);

#endif
