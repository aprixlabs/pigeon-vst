#pragma once

#include "pluginterfaces/vst/vsttypes.h"

namespace ndi_vst::output {

enum ParamIDs : Steinberg::Vst::ParamID {
    kParamOutputNameEdit = 110,  // UI-only CTextEdit tag
    kParamChannel = 121,         // VST3 parameter: channel preset [0..30]
    kParamChannelLabel = 122,    // UI-only CTextLabel overlay
    kParamChannelMenu = 123,     // UI-only COptionMenu tag for filtered channel list
    kParamAudioLevel = 141,      // VST3 parameter: audio level preset [0..4]
    kParamAudioLevelLabel = 142, // UI-only CTextLabel overlay
    kParamHelpButton = 160,      // UI-only Help CTextButton
};

} // namespace ndi_vst::output
