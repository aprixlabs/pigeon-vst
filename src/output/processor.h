#pragma once

#include "common/ndi_output_manager.h"
#include "public.sdk/source/vst/vstaudioeffect.h"

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace ndi_vst::output {

class NdiOutputProcessor : public Steinberg::Vst::AudioEffect {
public:
    NdiOutputProcessor();
    ~NdiOutputProcessor() override;

    static Steinberg::FUnknown* createInstance(void* /*context*/) {
        return static_cast<Steinberg::Vst::IAudioProcessor*>(new NdiOutputProcessor);
    }

    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API terminate() SMTG_OVERRIDE;

    Steinberg::tresult PLUGIN_API setBusArrangements(
        Steinberg::Vst::SpeakerArrangement* inputs,
        Steinberg::int32 numIns,
        Steinberg::Vst::SpeakerArrangement* outputs,
        Steinberg::int32 numOuts) SMTG_OVERRIDE;

    Steinberg::tresult PLUGIN_API canProcessSampleSize(Steinberg::int32 symbolicSampleSize) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API setupProcessing(Steinberg::Vst::ProcessSetup& setup) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API setActive(Steinberg::TBool state) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API process(Steinberg::Vst::ProcessData& data) SMTG_OVERRIDE;

    Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream* state) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API getState(Steinberg::IBStream* state) SMTG_OVERRIDE;

    Steinberg::tresult PLUGIN_API notify(Steinberg::Vst::IMessage* message) SMTG_OVERRIDE;

private:
    void syncSlotConfiguration();
    void sendBusChannelCountToController();
    void sendOutputNameToController();

    std::atomic<Steinberg::int32> channelPreset_{16}; // Stereo, 1-2
    std::atomic<Steinberg::int32> audioLevelPreset_{0}; // 0dB
    Steinberg::int32 trackChannels_{2};

    std::mutex nameMutex_;
    std::string outputName_{"Pigeon Output"};
    bool active_ = false;

    NdiOutputManager::SlotPtr slot_;
    std::vector<float> floatConversionScratch_;
    std::vector<const float*> floatChannelPtrs_;
};

} // namespace ndi_vst::output
