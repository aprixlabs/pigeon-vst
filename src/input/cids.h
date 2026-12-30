#pragma once

#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/vst/vsttypes.h"

namespace ndi_vst::input {

// Unique VST3 Class IDs for Pigeon Input (Linux native implementation)
static const Steinberg::FUID kProcessorUID(0x4E444949, 0x4E505554, 0x4C494E55, 0x58505231);
static const Steinberg::FUID kControllerUID(0x4E444949, 0x4E505554, 0x4C494E55, 0x58435431);

#define NDIInputVST3Category Steinberg::Vst::PlugType::kFxNetwork

} // namespace ndi_vst::input
