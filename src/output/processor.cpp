#include "output/processor.h"
#include "output/cids.h"
#include "output/paramids.h"
#include "common/channel_config.h"

#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/vstspeaker.h"
#include "public.sdk/source/vst/utility/stringconvert.h"
#include "public.sdk/source/vst/vstaudioprocessoralgo.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ndi_vst::output {

namespace {
constexpr Steinberg::int32 kStateMagic = 0x4E44494F; // "NDIO"
constexpr Steinberg::int32 kStateVersion = 1;
constexpr int32_t kMaxNdiAudioChannels = 16;
} // namespace

NdiOutputProcessor::NdiOutputProcessor() {
    setControllerClass(kControllerUID);
}

NdiOutputProcessor::~NdiOutputProcessor() {
    if (slot_) {
        NdiOutputManager::instance().unregisterSlot(slot_);
        slot_.reset();
    }
}

Steinberg::tresult PLUGIN_API NdiOutputProcessor::initialize(Steinberg::FUnknown* context) {
    const auto result = AudioEffect::initialize(context);
    if (result != Steinberg::kResultOk) {
        return result;
    }

    addAudioInput(STR16("Audio In"), Steinberg::Vst::SpeakerArr::kStereo);
    addAudioOutput(STR16("Audio Out"), Steinberg::Vst::SpeakerArr::kStereo);
    trackChannels_ = 2;

    if (!slot_) {
        slot_ = NdiOutputManager::instance().registerSlot();
    }

    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API NdiOutputProcessor::terminate() {
    active_ = false;
    if (slot_) {
        NdiOutputManager::instance().unregisterSlot(slot_);
        slot_.reset();
    }
    return AudioEffect::terminate();
}

Steinberg::tresult PLUGIN_API NdiOutputProcessor::setBusArrangements(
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
    syncSlotConfiguration();
    sendBusChannelCountToController();
    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API NdiOutputProcessor::canProcessSampleSize(Steinberg::int32 symbolicSampleSize) {
    if (symbolicSampleSize == Steinberg::Vst::kSample32 ||
        symbolicSampleSize == Steinberg::Vst::kSample64) {
        return Steinberg::kResultTrue;
    }
    return Steinberg::kResultFalse;
}

Steinberg::tresult PLUGIN_API NdiOutputProcessor::setupProcessing(Steinberg::Vst::ProcessSetup& setup) {
    const auto result = AudioEffect::setupProcessing(setup);
    if (result == Steinberg::kResultOk) {
        const size_t minScratch = static_cast<size_t>(std::max<Steinberg::int32>(setup.maxSamplesPerBlock, 1)) * kMaxNdiAudioChannels;
        if (floatConversionScratch_.size() < minScratch) {
            floatConversionScratch_.resize(minScratch, 0.0f);
        }
        floatChannelPtrs_.resize(kMaxNdiAudioChannels, nullptr);
        if (slot_) {
            NdiOutputManager::instance().prepareSlot(slot_, setup.maxSamplesPerBlock);
        }
    }
    return result;
}

Steinberg::tresult PLUGIN_API NdiOutputProcessor::setActive(Steinberg::TBool state) {
    active_ = (state != 0);
    syncSlotConfiguration();
    if (active_) {
        sendBusChannelCountToController();
        sendOutputNameToController();
    }
    return AudioEffect::setActive(state);
}

void NdiOutputProcessor::syncSlotConfiguration() {
    if (!slot_) {
        return;
    }
    std::string nameCopy;
    {
        std::lock_guard<std::mutex> lock(nameMutex_);
        nameCopy = outputName_;
    }
    const auto& mapping = getChannelMapping(channelPreset_.load(std::memory_order_relaxed));
    NdiOutputManager::instance().configureSlot(
        slot_, nameCopy, mapping.offset, mapping.count, active_);
}

Steinberg::tresult PLUGIN_API NdiOutputProcessor::process(Steinberg::Vst::ProcessData& data) {
    bool channelChanged = false;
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
                        if (channelPreset_.exchange(idx, std::memory_order_relaxed) != idx) {
                            channelChanged = true;
                        }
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

    if (channelChanged && slot_) {
        const auto& mapping = getChannelMapping(channelPreset_.load(std::memory_order_relaxed));
        NdiOutputManager::instance().updateSlotChannelsRT(slot_, mapping.offset, mapping.count);
    }

    if (data.numInputs == 0 || data.numOutputs == 0 || !data.inputs || !data.outputs) {
        return Steinberg::kResultOk;
    }

    const Steinberg::int32 inChannels = data.inputs[0].numChannels;
    const Steinberg::int32 outChannels = data.outputs[0].numChannels;
    const Steinberg::int32 numSamples = data.numSamples;
    const Steinberg::int32 copyChannels = std::min(inChannels, outChannels);

    // Pass-through host audio cleanly (never overwrite input when in != out).
    if (numSamples > 0) {
        const uint32_t frameBytes = Steinberg::Vst::getSampleFramesSizeInBytes(processSetup, numSamples);
        void** inPtrs = Steinberg::Vst::getChannelBuffersPointer(processSetup, data.inputs[0]);
        void** outPtrs = Steinberg::Vst::getChannelBuffersPointer(processSetup, data.outputs[0]);
        for (Steinberg::int32 c = 0; c < outChannels; ++c) {
            if (c < copyChannels && inPtrs[c] && outPtrs[c]) {
                if (inPtrs[c] != outPtrs[c]) {
                    std::memcpy(outPtrs[c], inPtrs[c], frameBytes);
                }
            } else if (outPtrs[c]) {
                std::memset(outPtrs[c], 0, frameBytes);
            }
        }
    }
    data.outputs[0].silenceFlags = data.inputs[0].silenceFlags;

    if (numSamples <= 0 || inChannels <= 0 || !slot_) {
        return Steinberg::kResultOk;
    }

    const float gain = getOutputAudioLevelGain(audioLevelPreset_.load(std::memory_order_relaxed));
    const int sampleRate = static_cast<int>(std::lround(processSetup.sampleRate > 0.0 ? processSetup.sampleRate : 48000.0));

    if (data.symbolicSampleSize == Steinberg::Vst::kSample32) {
        auto** in32 = data.inputs[0].channelBuffers32;
        NdiOutputManager::instance().submitAudio(
            slot_, sampleRate, numSamples, in32, inChannels, gain);
    } else {
        auto** in64 = data.inputs[0].channelBuffers64;
        const int32_t chans = std::min<int32_t>(inChannels, kMaxNdiAudioChannels);
        const size_t needed = static_cast<size_t>(chans) * static_cast<size_t>(numSamples);
        if (needed > floatConversionScratch_.size() || static_cast<size_t>(chans) > floatChannelPtrs_.size()) {
            return Steinberg::kResultOk;
        }
        for (int32_t c = 0; c < chans; ++c) {
            float* dst = floatConversionScratch_.data() + static_cast<size_t>(c) * numSamples;
            floatChannelPtrs_[c] = dst;
            if (in64[c]) {
                for (Steinberg::int32 s = 0; s < numSamples; ++s) {
                    dst[s] = static_cast<float>(in64[c][s]);
                }
            } else {
                std::memset(dst, 0, static_cast<size_t>(numSamples) * sizeof(float));
            }
        }
        NdiOutputManager::instance().submitAudio(
            slot_, sampleRate, numSamples, floatChannelPtrs_.data(), chans, gain);
    }

    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API NdiOutputProcessor::setState(Steinberg::IBStream* state) {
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

    std::string savedName = "Pigeon Output";
    if (const char* s = streamer.readStr8()) {
        if (s[0] != '\0') {
            savedName = s;
        }
        delete[] s;
    }

    channelPreset_.store(std::clamp(savedChan, 0, kNumChannelPresets - 1));
    audioLevelPreset_.store(std::clamp(savedLevel, 0, kNumAudioLevelPresets - 1));

    {
        std::lock_guard<std::mutex> lock(nameMutex_);
        outputName_ = savedName;
    }

    syncSlotConfiguration();
    sendOutputNameToController();
    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API NdiOutputProcessor::getState(Steinberg::IBStream* state) {
    if (!state) {
        return Steinberg::kResultFalse;
    }

    Steinberg::IBStreamer streamer(state, kLittleEndian);
    streamer.writeInt32(kStateMagic);
    streamer.writeInt32(kStateVersion);
    streamer.writeInt32(channelPreset_.load());
    streamer.writeInt32(audioLevelPreset_.load());

    std::string nameCopy;
    {
        std::lock_guard<std::mutex> lock(nameMutex_);
        nameCopy = outputName_;
    }
    streamer.writeStr8(nameCopy.c_str());

    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API NdiOutputProcessor::notify(Steinberg::Vst::IMessage* message) {
    if (!message) {
        return Steinberg::kInvalidArgument;
    }

    if (Steinberg::FIDStringsEqual(message->getMessageID(), "SetOutputName")) {
        if (auto* attrs = message->getAttributes()) {
            Steinberg::Vst::TChar buf[512] = {};
            if (attrs->getString("name", buf, sizeof(buf)) == Steinberg::kResultOk) {
                std::string next = Steinberg::Vst::StringConvert::convert(buf);
                if (next.empty()) {
                    next = "Pigeon Output";
                }
                {
                    std::lock_guard<std::mutex> lock(nameMutex_);
                    outputName_ = next;
                }
                syncSlotConfiguration();
            }
        }
        return Steinberg::kResultOk;
    }

    if (Steinberg::FIDStringsEqual(message->getMessageID(), "RequestSync")) {
        sendBusChannelCountToController();
        sendOutputNameToController();
        return Steinberg::kResultOk;
    }

    return AudioEffect::notify(message);
}

void NdiOutputProcessor::sendBusChannelCountToController() {
    if (auto msg = Steinberg::owned(allocateMessage())) {
        msg->setMessageID("BusChannelCount");
        msg->getAttributes()->setInt("channels", trackChannels_);
        sendMessage(msg);
    }
}

void NdiOutputProcessor::sendOutputNameToController() {
    std::string nameCopy;
    {
        std::lock_guard<std::mutex> lock(nameMutex_);
        nameCopy = outputName_;
    }
    if (auto msg = Steinberg::owned(allocateMessage())) {
        msg->setMessageID("OutputNameChanged");
        const auto u16 = Steinberg::Vst::StringConvert::convert(nameCopy);
        msg->getAttributes()->setString("name", Steinberg::Vst::toTChar(u16));
        sendMessage(msg);
    }
}

} // namespace ndi_vst::output
