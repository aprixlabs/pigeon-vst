#pragma once

#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/vst/vsttypes.h"

namespace ndi_vst::output {

// Unique VST3 Class IDs for Pigeon Output (Linux native implementation)
static const Steinberg::FUID kProcessorUID(0x4E44494F, 0x55545055, 0x544C494E, 0x55585031);
static const Steinberg::FUID kControllerUID(0x4E44494F, 0x55545055, 0x544C494E, 0x55584331);

#define NDIOutputVST3Category Steinberg::Vst::PlugType::kFxNetwork

} // namespace ndi_vst::output
