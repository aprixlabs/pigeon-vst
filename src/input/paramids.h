#pragma once

#include "pluginterfaces/vst/vsttypes.h"

namespace ndi_vst::input {

// Control tags & VST parameter IDs aligned with plug.uidesc
enum ParamIDs : Steinberg::Vst::ParamID {
    kParamNdiSourceMenu = 103,    // UI-only COptionMenu tag for NDI source picker
    kParamNdiSourceLabel = 104,   // UI-only CTextLabel overlay
    kParamChannel = 121,          // VST3 parameter: channel preset [0..30]
    kParamChannelLabel = 122,     // UI-only CTextLabel overlay
    kParamChannelMenu = 123,      // UI-only COptionMenu tag for filtered channel list
    kParamAudioLevel = 141,       // VST3 parameter: audio level preset [0..4]
    kParamAudioLevelLabel = 142,  // UI-only CTextLabel overlay
    kParamHelpButton = 160,       // UI-only Help CTextButton
};

} // namespace ndi_vst::input
