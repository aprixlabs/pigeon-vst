#pragma once

#include <cstdint>
#include <vector>

#include "pluginterfaces/vst/vsttypes.h"

namespace ndi_vst {

struct ChannelMapping {
    int32_t offset = 0;  // 0-based start channel in NDI stream
    int32_t count = 1;   // number of channels (1, 2, 4, 8, or 16)
    const char* label = "";
};

constexpr int32_t kNumChannelPresets = 31;
constexpr int32_t kDefaultChannelPreset = 16; // "Stereo, 1-2"

// Returns channel preset mapping for index [0, 30]. Clamps out-of-range indices.
const ChannelMapping& getChannelMapping(int32_t presetIndex);

// Returns how many presets are selectable for a given track channel count (per Manual.pdf 1.1.2):
//   1 ch  -> 16 (Mono 1..16)
//   2-3   -> 24 (Mono + Stereo)
//   4-7   -> 28 (+ Quad)
//   8-15  -> 30 (+ 8 Channel)
//   16+   -> 31 (+ 16 Channel)
int32_t getSelectablePresetCount(int32_t trackChannels);

// Returns the closest valid preset index allowed by trackChannels.
int32_t clampPresetToTrackChannels(int32_t presetIndex, int32_t trackChannels);

// Audio Level presets (5 options, index 0..4)
constexpr int32_t kNumAudioLevelPresets = 5;
constexpr int32_t kDefaultAudioLevelPreset = 0; // "0dB"

const char* getInputAudioLevelLabel(int32_t index);
const char* getOutputAudioLevelLabel(int32_t index);

// Linear gain multiplier for Input (attenuation: 0, -6, -12, -14, -20 dB)
float getInputAudioLevelGain(int32_t index);
// Linear gain multiplier for Output (boost: 0, +6, +12, +14, +20 dB)
float getOutputAudioLevelGain(int32_t index);

// Returns whether a SpeakerArrangement is supported by our 1-in/1-out audio bus
// (any arrangement with 1..16 channels; matching input/output arrangements).
bool isSupportedSpeakerArrangement(Steinberg::Vst::SpeakerArrangement arr);

// Maps channel count (1..16) to a canonical SpeakerArrangement when needed.
Steinberg::Vst::SpeakerArrangement defaultArrangementForChannels(int32_t channels);

} // namespace ndi_vst
