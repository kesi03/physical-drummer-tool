#ifndef PD_PLUGIN_CONFIG_H
#define PD_PLUGIN_CONFIG_H

/* CPLUG configuration for Physical Drummer. Force-included into the
   plugin translation units by CMake (the CPLUG way), see CMakeLists. */

#define CPLUG_IS_INSTRUMENT    1
#define CPLUG_WANT_GUI         1
#define CPLUG_GUI_RESIZABLE    1
#define CPLUG_WANT_MIDI_INPUT  1
#define CPLUG_WANT_MIDI_OUTPUT 0

#define CPLUG_COMPANY_NAME   "Kester Simm"
#define CPLUG_COMPANY_EMAIL  ""
#define CPLUG_PLUGIN_NAME    "Physical Drummer"
#define CPLUG_PLUGIN_URI     "urn:org.fmvibe:physical-drummer"
/* Version comes from the CMake project version (pd_version.h). */
#if __has_include("pd_version.h")
#include "pd_version.h"
#define CPLUG_PLUGIN_VERSION PD_VERSION
#else
#define CPLUG_PLUGIN_VERSION "1.0.1"
#endif

#define CPLUG_VST3_CATEGORIES "Instrument|Drum"

#define CPLUG_VST3_TUID_COMPONENT  'PhDr', 'comp', '0001', 0
#define CPLUG_VST3_TUID_CONTROLLER 'PhDr', 'edit', '0001', 0

#define CPLUG_CLAP_ID          "org.fmvibe.physical-drummer"
#define CPLUG_CLAP_DESCRIPTION "Physical-modelling drum and percussion workstation (the VIBE FM Physical Drummer engine)"
#define CPLUG_CLAP_FEATURES    CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_DRUM, CLAP_PLUGIN_FEATURE_STEREO

#endif
