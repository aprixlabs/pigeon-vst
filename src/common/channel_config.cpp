#include "common/channel_config.h"

#include "pluginterfaces/vst/vstspeaker.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace ndi_vst {

namespace {

constexpr std::array<ChannelMapping, kNumChannelPresets> kChannelMappings = {{
    // Mono (0..15)
    {0, 1, "Mono, 1"},
    {1, 1, "Mono, 2"},
    {2, 1, "Mono, 3"},
    {3, 1, "Mono, 4"},
    {4, 1, "Mono, 5"},
    {5, 1, "Mono, 6"},
    {6, 1, "Mono, 7"},
    {7, 1, "Mono, 8"},
    {8, 1, "Mono, 9"},
    {9, 1, "Mono, 10"},
    {10, 1, "Mono, 11"},
    {11, 1, "Mono, 12"},
    {12, 1, "Mono, 13"},
    {13, 1, "Mono, 14"},
    {14, 1, "Mono, 15"},
    {15, 1, "Mono, 16"},
    // Stereo (16..23)
    {0, 2, "Stereo, 1-2"},
    {2, 2, "Stereo, 3-4"},
    {4, 2, "Stereo, 5-6"},
    {6, 2, "Stereo, 7-8"},
    {8, 2, "Stereo, 9-10"},
    {10, 2, "Stereo, 11-12"},
    {12, 2, "Stereo, 13-14"},
    {14, 2, "Stereo, 15-16"},
    // Quad (24..27)
    {0, 4, "Quad, 1-4"},
    {4, 4, "Quad, 5-8"},
    {8, 4, "Quad, 9-12"},
    {12, 4, "Quad, 13-16"},
    // 8 Channel (28..29)
    {0, 8, "8 Channel, 1-8"},
    {8, 8, "8 Channel, 9-16"},
    // 16 Channel (30)
    {0, 16, "16 Channel, 1-16"},
}};

constexpr std::array<const char*, kNumAudioLevelPresets> kInputLevelLabels = {{
    "0dB",
    "-6dB",
    "-12dB",
    "-14dB (EBU level)",
    "-20dB (SMPTE level)",
}};

constexpr std::array<const char*, kNumAudioLevelPresets> kOutputLevelLabels = {{
    "0dB",
    "+6dB",
    "+12dB",
    "+14dB (EBU level)",
    "+20dB (SMPTE level)",
}};

constexpr std::array<float, kNumAudioLevelPresets> kLevelDb = {{
    0.0f, 6.0f, 12.0f, 14.0f, 20.0f
}};

inline float dbToLinear(float db) {
    return std::pow(10.0f, db / 20.0f);
}

} // namespace

const ChannelMapping& getChannelMapping(int32_t presetIndex) {
    const int32_t idx = std::clamp(presetIndex, 0, kNumChannelPresets - 1);
    return kChannelMappings[static_cast<size_t>(idx)];
}

int32_t getSelectablePresetCount(int32_t trackChannels) {
    if (trackChannels >= 16) return 31;
    if (trackChannels >= 8)  return 30;
    if (trackChannels >= 4)  return 28;
    if (trackChannels >= 2)  return 24;
    return 16;
}

int32_t clampPresetToTrackChannels(int32_t presetIndex, int32_t trackChannels) {
    const int32_t maxCount = getSelectablePresetCount(trackChannels);
    const int32_t idx = std::clamp(presetIndex, 0, kNumChannelPresets - 1);
    if (idx < maxCount) {
        return idx;
    }
    // Fall back to the largest group starting at channel 0 that fits the track.
    if (trackChannels >= 8) return 28; // 8 Channel, 1-8
    if (trackChannels >= 4) return 24; // Quad, 1-4
    if (trackChannels >= 2) return 16; // Stereo, 1-2
    return 0;                          // Mono, 1
}

const char* getInputAudioLevelLabel(int32_t index) {
    return kInputLevelLabels[static_cast<size_t>(std::clamp(index, 0, kNumAudioLevelPresets - 1))];
}

const char* getOutputAudioLevelLabel(int32_t index) {
    return kOutputLevelLabels[static_cast<size_t>(std::clamp(index, 0, kNumAudioLevelPresets - 1))];
}

float getInputAudioLevelGain(int32_t index) {
    const int32_t idx = std::clamp(index, 0, kNumAudioLevelPresets - 1);
    return dbToLinear(-kLevelDb[static_cast<size_t>(idx)]);
}

float getOutputAudioLevelGain(int32_t index) {
    const int32_t idx = std::clamp(index, 0, kNumAudioLevelPresets - 1);
    return dbToLinear(kLevelDb[static_cast<size_t>(idx)]);
}

bool isSupportedSpeakerArrangement(Steinberg::Vst::SpeakerArrangement arr) {
    const auto count = Steinberg::Vst::SpeakerArr::getChannelCount(arr);
    return count >= 1 && count <= 16;
}

Steinberg::Vst::SpeakerArrangement defaultArrangementForChannels(int32_t channels) {
    using namespace Steinberg::Vst::SpeakerArr;
    switch (channels) {
        case 1:  return kMono;
        case 2:  return kStereo;
        case 3:  return k30Music;
        case 4:  return k40Music;
        case 5:  return k50;
        case 6:  return k51;
        case 7:  return k70Music;
        case 8:  return k71Music;
        case 16: return kAmbi3rdOrderACN;
        default: return kStereo;
    }
}

} // namespace ndi_vst
