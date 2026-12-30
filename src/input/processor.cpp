#include "input/processor.h"
#include "input/cids.h"
#include "input/paramids.h"
#include "common/channel_config.h"
#include "common/ndi_finder.h"
#include "common/ndi_loader.h"

#include "base/source/fstreamer.h"
#include "base/source/fstring.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/vstspeaker.h"
#include "public.sdk/source/vst/utility/stringconvert.h"
#include "public.sdk/source/vst/vstaudioprocessoralgo.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ndi_vst::input {

namespace {
constexpr Steinberg::int32 kStateMagic = 0x4E444949; // "NDII"
constexpr Steinberg::int32 kStateVersion = 1;
constexpr int32_t kMaxNdiAudioChannels = 16;
} // namespace

NdiInputProcessor::NdiInputProcessor() {
    setControllerClass(kControllerUID);
}

NdiInputProcessor::~NdiInputProcessor() {
    destroyReceiver();
    if (ndiRuntimeAcquired_) {
        NdiRuntime::instance().release();
        ndiRuntimeAcquired_ = false;
    }
}

Steinberg::tresult PLUGIN_API NdiInputProcessor::initialize(Steinberg::FUnknown* context) {
    const auto result = AudioEffect::initialize(context);
    if (result != Steinberg::kResultOk) {
        return result;
    }

    addAudioInput(STR16("Audio In"), Steinberg::Vst::SpeakerArr::kStereo);
    addAudioOutput(STR16("Audio Out"), Steinberg::Vst::SpeakerArr::kStereo);
    trackChannels_ = 2;

    if (!ndiRuntimeAcquired_) {
        ndiRuntimeAcquired_ = (NdiRuntime::instance().acquire() != nullptr);
    }

    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API NdiInputProcessor::terminate() {
    destroyReceiver();
    if (ndiRuntimeAcquired_) {
        NdiRuntime::instance().release();
        ndiRuntimeAcquired_ = false;
    }
    return AudioEffect::terminate();
}

Steinberg::tresult PLUGIN_API NdiInputProcessor::setBusArrangements(
    Steinberg::Vst::SpeakerArrangement* inputs,
    Steinberg::int32 numIns,
    Steinberg::Vst::SpeakerArrangement* outputs,
    Steinberg::int32 numOuts) {
    if (numIns != 1 || numOuts != 1 || !inputs || !outputs) {
        return Steinberg::kResultFalse;
    }

    const auto inCount = Steinberg::Vst::SpeakerArr::getChannelCount(inputs[0]);
    const auto outCount = Steinberg::Vst::SpeakerArr::getChannelCount(outputs[0]);
    if (inCount != outCount || !isSupportedSpeakerArrangement(inputs[0])) {
        return Steinberg::kResultFalse;
    }

    if (auto* inBus = getAudioInput(0)) {
        inBus->setArrangement(inputs[0]);
    }
    if (auto* outBus = getAudioOutput(0)) {
        outBus->setArrangement(outputs[0]);
    }

    trackChannels_ = inCount;
    const auto clamped = clampPresetToTrackChannels(channelPreset_.load(), trackChannels_);
    channelPreset_.store(clamped);
    sendBusChannelCountToController();
    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API NdiInputProcessor::canProcessSampleSize(Steinberg::int32 symbolicSampleSize) {
    if (symbolicSampleSize == Steinberg::Vst::kSample32 ||
        symbolicSampleSize == Steinberg::Vst::kSample64) {
        return Steinberg::kResultTrue;
    }
    return Steinberg::kResultFalse;
}

Steinberg::tresult PLUGIN_API NdiInputProcessor::setupProcessing(Steinberg::Vst::ProcessSetup& setup) {
    const auto result = AudioEffect::setupProcessing(setup);
    if (result == Steinberg::kResultOk) {
        const size_t minScratch = static_cast<size_t>(std::max<Steinberg::int32>(setup.maxSamplesPerBlock, 1)) * kMaxNdiAudioChannels;
        if (captureScratch_.size() < minScratch) {
            captureScratch_.resize(minScratch, 0.0f);
        }
    }
    return result;
}

Steinberg::tresult PLUGIN_API NdiInputProcessor::setActive(Steinberg::TBool state) {
    active_ = (state != 0);
    if (active_) {
        std::string srcName;
        std::string srcUrl;
        {
            std::lock_guard<std::mutex> lock(sourceMutex_);
            srcName = selectedSourceName_;
            srcUrl = selectedSourceUrl_;
        }
        if (!srcName.empty()) {
            reconnectReceiver(srcName, srcUrl);
        }
        sendBusChannelCountToController();
        sendSourceNameToController();
    } else {
        destroyReceiver();
    }
    return AudioEffect::setActive(state);
}

void NdiInputProcessor::reconnectReceiver(const std::string& sourceName, const std::string& urlAddress) {
    std::lock_guard<std::mutex> rLock(receiverMutex_);

    if (sourceName.empty()) {
        const NDIlib_v6* ndi = NdiRuntime::instance().get();
        if (ndi) {
            if (framesync_ && ndi->framesync_destroy) {
                ndi->framesync_destroy(framesync_);
            }
            if (receiver_ && ndi->recv_destroy) {
                ndi->recv_destroy(receiver_);
            }
        }
        framesync_ = nullptr;
        receiver_ = nullptr;
        connectedSourceName_.clear();
        return;
    }

    if (receiver_ && framesync_ && connectedSourceName_ == sourceName) {
        return;
    }

    const NDIlib_v6* ndi = NdiRuntime::instance().get();
    if (!ndi || !ndi->recv_create_v3 || !ndi->framesync_create) {
        return;
    }

    if (framesync_ && ndi->framesync_destroy) {
        ndi->framesync_destroy(framesync_);
        framesync_ = nullptr;
    }
    if (receiver_ && ndi->recv_destroy) {
        ndi->recv_destroy(receiver_);
        receiver_ = nullptr;
    }
    connectedSourceName_.clear();

    std::string resolvedUrl = urlAddress;
    if (resolvedUrl.empty()) {
        NdiFinderService::instance().findSourceUrl(sourceName, resolvedUrl);
    }

    NDIlib_recv_create_v3_t recvDesc{};
    recvDesc.source_to_connect_to.p_ndi_name = sourceName.c_str();
    recvDesc.source_to_connect_to.p_url_address = resolvedUrl.empty() ? nullptr : resolvedUrl.c_str();
    recvDesc.color_format = NDIlib_recv_color_format_fastest;
    recvDesc.bandwidth = NDIlib_recv_bandwidth_audio_only;
    recvDesc.allow_video_fields = false;
    recvDesc.p_ndi_recv_name = "Pigeon Input VST3";

    receiver_ = ndi->recv_create_v3(&recvDesc);
    if (!receiver_) {
        return;
    }

    framesync_ = ndi->framesync_create(receiver_);
    if (!framesync_) {
        if (ndi->recv_destroy) {
            ndi->recv_destroy(receiver_);
        }
        receiver_ = nullptr;
        return;
    }

    connectedSourceName_ = sourceName;
}

void NdiInputProcessor::destroyReceiver() {
    std::lock_guard<std::mutex> rLock(receiverMutex_);
    const NDIlib_v6* ndi = NdiRuntime::instance().get();
    if (ndi) {
        if (framesync_ && ndi->framesync_destroy) {
            ndi->framesync_destroy(framesync_);
        }
        if (receiver_ && ndi->recv_destroy) {
            ndi->recv_destroy(receiver_);
        }
    }
    framesync_ = nullptr;
    receiver_ = nullptr;
    connectedSourceName_.clear();
}

Steinberg::tresult PLUGIN_API NdiInputProcessor::process(Steinberg::Vst::ProcessData& data) {
    if (auto* paramChanges = data.inputParameterChanges) {
        const auto count = paramChanges->getParameterCount();
        for (Steinberg::int32 i = 0; i < count; ++i) {
            if (auto* queue = paramChanges->getParameterData(i)) {
                const auto numPoints = queue->getPointCount();
                if (numPoints <= 0) {
                    continue;
                }
                Steinberg::Vst::ParamValue value = 0.0;
                Steinberg::int32 offset = 0;
                if (queue->getPoint(numPoints - 1, offset, value) != Steinberg::kResultTrue) {
                    continue;
                }
                switch (queue->getParameterId()) {
                    case kParamChannel: {
                        const auto idx = static_cast<Steinberg::int32>(
                            std::lround(std::clamp(value, 0.0, 1.0) * (kNumChannelPresets - 1)));
                        channelPreset_.store(idx, std::memory_order_relaxed);
                        break;
                    }
                    case kParamAudioLevel: {
                        const auto idx = static_cast<Steinberg::int32>(
                            std::lround(std::clamp(value, 0.0, 1.0) * (kNumAudioLevelPresets - 1)));
                        audioLevelPreset_.store(idx, std::memory_order_relaxed);
                        break;
                    }
                    default:
                        break;
                }
            }
        }
    }

    if (data.numOutputs == 0 || !data.outputs) {
        return Steinberg::kResultOk;
    }

    const Steinberg::int32 outChannels = data.outputs[0].numChannels;
    const Steinberg::int32 numSamples = data.numSamples;
    if (outChannels <= 0) {
        return Steinberg::kResultOk;
    }

    if (numSamples <= 0) {
        data.outputs[0].silenceFlags = Steinberg::Vst::getChannelMask(outChannels);
        return Steinberg::kResultOk;
    }

    const ChannelMapping& mapping = getChannelMapping(channelPreset_.load(std::memory_order_relaxed));
    const float gain = getInputAudioLevelGain(audioLevelPreset_.load(std::memory_order_relaxed));

    // Determine how many NDI channels we need to pull so offset + count are available.
    const int32_t activeBusChans = std::min<int32_t>(outChannels, mapping.count);
    const int32_t requiredNdiChans = std::clamp(mapping.offset + activeBusChans, 1, kMaxNdiAudioChannels);

    bool captured = false;
    NDIlib_audio_frame_v2_t audioFrame{};
    const NDIlib_v6* ndi = NdiRuntime::instance().get();

    // Non-blocking try_lock on audio thread: if receiver is being switched on UI/message thread,
    // output silence for this block rather than blocking real-time audio.
    if (ndi && ndi->framesync_capture_audio && ndi->framesync_free_audio) {
        std::unique_lock<std::mutex> rLock(receiverMutex_, std::try_to_lock);
        if (rLock.owns_lock() && framesync_) {
            const int sampleRate = static_cast<int>(std::lround(processSetup.sampleRate > 0.0 ? processSetup.sampleRate : 48000.0));
            ndi->framesync_capture_audio(framesync_, &audioFrame, sampleRate, requiredNdiChans, numSamples);
            if (audioFrame.p_data && audioFrame.no_samples > 0 && audioFrame.no_channels > 0) {
                captured = true;
                const int32_t frameStrideSamples = audioFrame.channel_stride_in_bytes > 0
                    ? static_cast<int32_t>(audioFrame.channel_stride_in_bytes / static_cast<int>(sizeof(float)))
                    : audioFrame.no_samples;
                const int32_t copySamples = std::min<int32_t>(numSamples, audioFrame.no_samples);

                if (data.symbolicSampleSize == Steinberg::Vst::kSample32) {
                    auto** out = data.outputs[0].channelBuffers32;
                    for (Steinberg::int32 c = 0; c < outChannels; ++c) {
                        const int32_t ndiChan = mapping.offset + c;
                        if (c < activeBusChans && ndiChan < audioFrame.no_channels && out[c]) {
                            const float* src = audioFrame.p_data + static_cast<size_t>(ndiChan) * frameStrideSamples;
                            for (int32_t s = 0; s < copySamples; ++s) {
                                out[c][s] = src[s] * gain;
                            }
                            if (copySamples < numSamples) {
                                std::memset(out[c] + copySamples, 0, static_cast<size_t>(numSamples - copySamples) * sizeof(float));
                            }
                        } else if (out[c]) {
                            std::memset(out[c], 0, static_cast<size_t>(numSamples) * sizeof(float));
                        }
                    }
                } else {
                    auto** out = data.outputs[0].channelBuffers64;
                    for (Steinberg::int32 c = 0; c < outChannels; ++c) {
                        const int32_t ndiChan = mapping.offset + c;
                        if (c < activeBusChans && ndiChan < audioFrame.no_channels && out[c]) {
                            const float* src = audioFrame.p_data + static_cast<size_t>(ndiChan) * frameStrideSamples;
                            for (int32_t s = 0; s < copySamples; ++s) {
                                out[c][s] = static_cast<double>(src[s]) * static_cast<double>(gain);
                            }
                            if (copySamples < numSamples) {
                                std::memset(out[c] + copySamples, 0, static_cast<size_t>(numSamples - copySamples) * sizeof(double));
                            }
                        } else if (out[c]) {
                            std::memset(out[c], 0, static_cast<size_t>(numSamples) * sizeof(double));
                        }
                    }
                }

                // Mark unused channels as silent, active channels as non-silent.
                Steinberg::uint64 silentMask = 0;
                for (Steinberg::int32 c = 0; c < outChannels && c < 64; ++c) {
                    const int32_t ndiChan = mapping.offset + c;
                    if (!(c < activeBusChans && ndiChan < audioFrame.no_channels)) {
                        silentMask |= (static_cast<Steinberg::uint64>(1) << c);
                    }
                }
                data.outputs[0].silenceFlags = silentMask;
            }
            ndi->framesync_free_audio(framesync_, &audioFrame);
        }
    }

    if (!captured) {
        if (data.symbolicSampleSize == Steinberg::Vst::kSample32) {
            auto** out = data.outputs[0].channelBuffers32;
            for (Steinberg::int32 c = 0; c < outChannels; ++c) {
                if (out[c]) {
                    std::memset(out[c], 0, static_cast<size_t>(numSamples) * sizeof(float));
                }
            }
        } else {
            auto** out = data.outputs[0].channelBuffers64;
            for (Steinberg::int32 c = 0; c < outChannels; ++c) {
                if (out[c]) {
                    std::memset(out[c], 0, static_cast<size_t>(numSamples) * sizeof(double));
                }
            }
        }
        data.outputs[0].silenceFlags = Steinberg::Vst::getChannelMask(outChannels);
    }

    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API NdiInputProcessor::setState(Steinberg::IBStream* state) {
    if (!state) {
        return Steinberg::kResultFalse;
    }

    Steinberg::IBStreamer streamer(state, kLittleEndian);
    Steinberg::int32 magic = 0;
    Steinberg::int32 version = 0;
    if (!streamer.readInt32(magic) || magic != kStateMagic || !streamer.readInt32(version)) {
        return Steinberg::kResultFalse;
    }

    Steinberg::int32 savedChan = kDefaultChannelPreset;
    Steinberg::int32 savedLevel = kDefaultAudioLevelPreset;
    if (!streamer.readInt32(savedChan) || !streamer.readInt32(savedLevel)) {
        return Steinberg::kResultFalse;
    }

    std::string savedSource;
    if (const char* s = streamer.readStr8()) {
        savedSource = s;
        delete[] s;
    }

    channelPreset_.store(std::clamp(savedChan, 0, kNumChannelPresets - 1));
    audioLevelPreset_.store(std::clamp(savedLevel, 0, kNumAudioLevelPresets - 1));

    {
        std::lock_guard<std::mutex> lock(sourceMutex_);
        selectedSourceName_ = savedSource;
        selectedSourceUrl_.clear();
    }

    if (active_) {
        reconnectReceiver(savedSource, "");
        sendSourceNameToController();
    }

    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API NdiInputProcessor::getState(Steinberg::IBStream* state) {
    if (!state) {
        return Steinberg::kResultFalse;
    }

    Steinberg::IBStreamer streamer(state, kLittleEndian);
    streamer.writeInt32(kStateMagic);
    streamer.writeInt32(kStateVersion);
    streamer.writeInt32(channelPreset_.load());
    streamer.writeInt32(audioLevelPreset_.load());

    std::string srcName;
    {
        std::lock_guard<std::mutex> lock(sourceMutex_);
        srcName = selectedSourceName_;
    }
    streamer.writeStr8(srcName.c_str());

    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API NdiInputProcessor::notify(Steinberg::Vst::IMessage* message) {
    if (!message) {
        return Steinberg::kInvalidArgument;
    }

    if (Steinberg::FIDStringsEqual(message->getMessageID(), "SelectNdiSource")) {
        auto* attrs = message->getAttributes();
        if (attrs) {
            Steinberg::Vst::TChar buf[512] = {};
            std::string name;
            std::string url;
            if (attrs->getString("name", buf, sizeof(buf)) == Steinberg::kResultOk) {
                name = Steinberg::Vst::StringConvert::convert(buf);
            }
            std::memset(buf, 0, sizeof(buf));
            if (attrs->getString("url", buf, sizeof(buf)) == Steinberg::kResultOk) {
                url = Steinberg::Vst::StringConvert::convert(buf);
            }
            {
                std::lock_guard<std::mutex> lock(sourceMutex_);
                selectedSourceName_ = name;
                selectedSourceUrl_ = url;
            }
            if (active_) {
                reconnectReceiver(name, url);
            }
        }
        return Steinberg::kResultOk;
    }

    if (Steinberg::FIDStringsEqual(message->getMessageID(), "RequestSync")) {
        sendBusChannelCountToController();
        sendSourceNameToController();
        return Steinberg::kResultOk;
    }

    return AudioEffect::notify(message);
}

void NdiInputProcessor::sendBusChannelCountToController() {
    if (auto msg = Steinberg::owned(allocateMessage())) {
        msg->setMessageID("BusChannelCount");
        msg->getAttributes()->setInt("channels", trackChannels_);
        sendMessage(msg);
    }
}

void NdiInputProcessor::sendSourceNameToController() {
    std::string srcName;
    {
        std::lock_guard<std::mutex> lock(sourceMutex_);
        srcName = selectedSourceName_;
    }
    if (auto msg = Steinberg::owned(allocateMessage())) {
        msg->setMessageID("SelectedNdiSource");
        const auto u16 = Steinberg::Vst::StringConvert::convert(srcName);
        msg->getAttributes()->setString("name", Steinberg::Vst::toTChar(u16));
        sendMessage(msg);
    }
}

} // namespace ndi_vst::input
