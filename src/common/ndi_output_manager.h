#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace ndi_vst {

// Coordinates NDI senders across all active NDI Output plugin instances.
// Per Manual.pdf 1.2.1 & 1.2.2:
// - Instances sharing the exact same Output Name combine into ONE NDIlib_send_instance_t.
// - The NDI stream channel count equals the highest configured channel index among
//   active contributors sharing that name (up to 16 channels).
// - If multiple instances write to overlapping channels, audio is summed.
class NdiOutputManager {
public:
    static NdiOutputManager& instance();

    class SlotHandle;
    using SlotPtr = std::shared_ptr<SlotHandle>;

    // Registers/unregisters an output processor instance.
    SlotPtr registerSlot();
    void unregisterSlot(const SlotPtr& slot);

    // Pre-allocates staging buffers for real-time audio submission (called from setupProcessing).
    void prepareSlot(const SlotPtr& slot, int32_t maxSamplesPerBlock);

    // Updates slot configuration (called from non-RT or processor state/param update).
    // Safe to call when name or channel mapping changes.
    void configureSlot(const SlotPtr& slot,
                       const std::string& outputName,
                       int32_t channelOffset,
                       int32_t channelCount,
                       bool active);

    // Real-time safe channel mapping update (non-blocking).
    void updateSlotChannelsRT(const SlotPtr& slot,
                              int32_t channelOffset,
                              int32_t channelCount);

    // Submits planar float audio from an output processor's audio callback.
    // Non-blocking with respect to NDI network/clocking (clock_audio = false).
    void submitAudio(const SlotPtr& slot,
                     int32_t sampleRate,
                     int32_t numSamples,
                     const float* const* channels,
                     int32_t numInputChannels,
                     float gain);

private:
    struct Group;
    struct Impl;

    NdiOutputManager();
    ~NdiOutputManager();

    NdiOutputManager(const NdiOutputManager&) = delete;
    NdiOutputManager& operator=(const NdiOutputManager&) = delete;

    std::unique_ptr<Impl> impl_;
};

} // namespace ndi_vst
