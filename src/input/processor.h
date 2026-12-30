#pragma once

#include "public.sdk/source/vst/vstaudioeffect.h"

#include <Processing.NDI.Lib.h>

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace ndi_vst::input {

class NdiInputProcessor : public Steinberg::Vst::AudioEffect {
public:
    NdiInputProcessor();
    ~NdiInputProcessor() override;

    static Steinberg::FUnknown* createInstance(void* /*context*/) {
        return static_cast<Steinberg::Vst::IAudioProcessor*>(new NdiInputProcessor);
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
    void reconnectReceiver(const std::string& sourceName, const std::string& urlAddress);
    void destroyReceiver();
    void sendBusChannelCountToController();
    void sendSourceNameToController();

    std::atomic<Steinberg::int32> channelPreset_{16}; // Stereo, 1-2
    std::atomic<Steinberg::int32> audioLevelPreset_{0}; // 0dB
    Steinberg::int32 trackChannels_{2};

    std::mutex sourceMutex_;
    std::string selectedSourceName_;
    std::string selectedSourceUrl_;

    std::mutex receiverMutex_;
    NDIlib_recv_instance_t receiver_ = nullptr;
    NDIlib_framesync_instance_t framesync_ = nullptr;
    std::string connectedSourceName_;
    bool ndiRuntimeAcquired_ = false;
    bool active_ = false;

    std::vector<float> captureScratch_;
};

} // namespace ndi_vst::input
