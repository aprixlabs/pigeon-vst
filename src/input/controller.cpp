#include "input/controller.h"
#include "input/cids.h"
#include "input/paramids.h"
#include "common/channel_config.h"
#include "common/ndi_editor.h"
#include "common/ndi_finder.h"
#include "common/ui_helpers.h"

#include "base/source/fstreamer.h"
#include "base/source/fstring.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "public.sdk/source/vst/utility/stringconvert.h"
#include "public.sdk/source/vst/vstparameters.h"

#include <algorithm>
#include <cmath>

namespace ndi_vst::input {

namespace {
constexpr Steinberg::int32 kStateMagic = 0x4E444949; // "NDII"
constexpr Steinberg::int32 kStateVersion = 1;
constexpr const char* kHelpUrl = "https://github.com/aprixlabs/pigeon-vst";
} // namespace

Steinberg::tresult PLUGIN_API NdiInputController::initialize(Steinberg::FUnknown* context) {
    const auto result = EditControllerEx1::initialize(context);
    if (result != Steinberg::kResultOk) {
        return result;
    }

    // Channel Number parameter (31 list entries, default index 16 = "Stereo, 1-2")
    auto* channelParam = new Steinberg::Vst::StringListParameter(
        STR16("Channel Number"),
        kParamChannel,
        nullptr,
        Steinberg::Vst::ParameterInfo::kCanAutomate | Steinberg::Vst::ParameterInfo::kIsList);
    for (Steinberg::int32 i = 0; i < kNumChannelPresets; ++i) {
        Steinberg::Vst::String128 str16{};
        Steinberg::Vst::StringConvert::convert(getChannelMapping(i).label, str16);
        channelParam->appendString(str16);
    }
    channelParam->getInfo().defaultNormalizedValue =
        static_cast<Steinberg::Vst::ParamValue>(kDefaultChannelPreset) / (kNumChannelPresets - 1);
    channelParam->setNormalized(channelParam->getInfo().defaultNormalizedValue);
    parameters.addParameter(channelParam);

    // Audio Level parameter (5 list entries, default index 0 = "0dB")
    auto* levelParam = new Steinberg::Vst::StringListParameter(
        STR16("Audio Level"),
        kParamAudioLevel,
        nullptr,
        Steinberg::Vst::ParameterInfo::kCanAutomate | Steinberg::Vst::ParameterInfo::kIsList);
    for (Steinberg::int32 i = 0; i < kNumAudioLevelPresets; ++i) {
        Steinberg::Vst::String128 str16{};
        Steinberg::Vst::StringConvert::convert(getInputAudioLevelLabel(i), str16);
        levelParam->appendString(str16);
    }
    levelParam->getInfo().defaultNormalizedValue = 0.0;
    levelParam->setNormalized(0.0);
    parameters.addParameter(levelParam);

    if (!finderAcquired_) {
        NdiFinderService::instance().acquire();
        finderAcquired_ = true;
    }

    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API NdiInputController::terminate() {
    refreshTimer_ = nullptr;
    if (finderAcquired_) {
        NdiFinderService::instance().release();
        finderAcquired_ = false;
    }
    return EditControllerEx1::terminate();
}

Steinberg::tresult PLUGIN_API NdiInputController::queryInterface(const Steinberg::TUID iid, void** obj) {
    return EditControllerEx1::queryInterface(iid, obj);
}

Steinberg::tresult PLUGIN_API NdiInputController::setComponentState(Steinberg::IBStream* state) {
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

    setParamNormalized(kParamChannel, plainParamToNormalized(kParamChannel, std::clamp(savedChan, 0, kNumChannelPresets - 1)));
    setParamNormalized(kParamAudioLevel, plainParamToNormalized(kParamAudioLevel, std::clamp(savedLevel, 0, kNumAudioLevelPresets - 1)));

    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        selectedSourceName_ = savedSource;
    }
    sourceMenuDirty_.store(true, std::memory_order_release);
    uiDirty_.store(true, std::memory_order_release);
    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API NdiInputController::setState(Steinberg::IBStream* /*state*/) {
    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API NdiInputController::getState(Steinberg::IBStream* /*state*/) {
    return Steinberg::kResultOk;
}

Steinberg::tresult PLUGIN_API NdiInputController::setParamNormalized(
    Steinberg::Vst::ParamID tag,
    Steinberg::Vst::ParamValue value) {
    const auto result = EditControllerEx1::setParamNormalized(tag, value);
    uiDirty_.store(true, std::memory_order_release);
    return result;
}

Steinberg::IPlugView* PLUGIN_API NdiInputController::createView(Steinberg::FIDString name) {
    if (Steinberg::FIDStringsEqual(name, Steinberg::Vst::ViewType::kEditor)) {
        return new ndi_vst::NdiVST3Editor(this, "MainView", "plug.uidesc");
    }
    return nullptr;
}

bool NdiInputController::isPrivateParameter(const Steinberg::Vst::ParamID paramID) {
    return paramID != kParamChannel && paramID != kParamAudioLevel;
}

Steinberg::tresult PLUGIN_API NdiInputController::notify(Steinberg::Vst::IMessage* message) {
    if (!message) {
        return Steinberg::kInvalidArgument;
    }

    if (Steinberg::FIDStringsEqual(message->getMessageID(), "BusChannelCount")) {
        Steinberg::int64 chans = 2;
        if (message->getAttributes() &&
            message->getAttributes()->getInt("channels", chans) == Steinberg::kResultOk) {
            trackChannels_.store(std::clamp(static_cast<Steinberg::int32>(chans), 1, 16), std::memory_order_relaxed);
            channelMenuDirty_.store(true, std::memory_order_release);
            uiDirty_.store(true, std::memory_order_release);
        }
        return Steinberg::kResultOk;
    }

    if (Steinberg::FIDStringsEqual(message->getMessageID(), "SelectedNdiSource")) {
        if (message->getAttributes()) {
            Steinberg::Vst::TChar buf[512] = {};
            if (message->getAttributes()->getString("name", buf, sizeof(buf)) == Steinberg::kResultOk) {
                const std::string utf8 = Steinberg::Vst::StringConvert::convert(buf);
                {
                    std::lock_guard<std::mutex> lock(stateMutex_);
                    selectedSourceName_ = utf8;
                }
                sourceMenuDirty_.store(true, std::memory_order_release);
                uiDirty_.store(true, std::memory_order_release);
            }
        }
        return Steinberg::kResultOk;
    }

    return EditControllerEx1::notify(message);
}

VSTGUI::CView* NdiInputController::verifyView(
    VSTGUI::CView* view,
    const VSTGUI::UIAttributes& /*attributes*/,
    const VSTGUI::IUIDescription* /*description*/,
    VSTGUI::VST3Editor* /*editor*/) {
    auto* control = dynamic_cast<VSTGUI::CControl*>(view);
    if (!control) {
        return view;
    }

    const auto tag = control->getTag();
    if (tag == kParamNdiSourceMenu) {
        if (auto* menu = dynamic_cast<VSTGUI::COptionMenu*>(control)) {
            sourceMenu_ = menu;
            sourceMenu_->setListener(this);
            sourceMenu_->registerOptionMenuListener(this);
            sourceMenu_->registerViewListener(this);
            populateSourceMenu();
        }
    } else if (tag == kParamNdiSourceLabel) {
        if (auto* label = dynamic_cast<VSTGUI::CTextLabel*>(control)) {
            sourceLabel_ = label;
            sourceLabel_->setListener(nullptr);
            sourceLabel_->setTextTruncateMode(VSTGUI::CTextLabel::kTruncateTail);
            sourceLabel_->registerViewListener(this);
        }
    } else if (tag == kParamChannelMenu) {
        if (auto* menu = dynamic_cast<VSTGUI::COptionMenu*>(control)) {
            channelMenu_ = menu;
            channelMenu_->setListener(this);
            channelMenu_->registerOptionMenuListener(this);
            channelMenu_->registerViewListener(this);
        }
    } else if (tag == kParamChannelLabel) {
        if (auto* label = dynamic_cast<VSTGUI::CTextLabel*>(control)) {
            channelLabel_ = label;
            channelLabel_->setListener(nullptr);
            channelLabel_->registerViewListener(this);
        }
    } else if (tag == kParamAudioLevel) {
        if (auto* menu = dynamic_cast<VSTGUI::COptionMenu*>(control)) {
            audioLevelMenu_ = menu;
            audioLevelMenu_->registerViewListener(this);
        }
    } else if (tag == kParamAudioLevelLabel) {
        if (auto* label = dynamic_cast<VSTGUI::CTextLabel*>(control)) {
            audioLevelLabel_ = label;
            audioLevelLabel_->setListener(nullptr);
            audioLevelLabel_->registerViewListener(this);
        }
    } else if (tag == kParamHelpButton) {
        if (auto* btn = dynamic_cast<VSTGUI::CTextButton*>(control)) {
            helpButton_ = btn;
            helpButton_->setListener(this);
            helpButton_->registerViewListener(this);
        }
    }

    return view;
}

void NdiInputController::didOpen(VSTGUI::VST3Editor* editor) {
    activeEditor_ = editor;
    if (auto msg = Steinberg::owned(allocateMessage())) {
        msg->setMessageID("RequestSync");
        sendMessage(msg);
    }

    channelMenuDirty_.store(false, std::memory_order_relaxed);
    sourceMenuDirty_.store(false, std::memory_order_relaxed);
    uiDirty_.store(false, std::memory_order_relaxed);
    populateChannelMenu();
    populateSourceMenu();
    updateLabels();

    lastFinderGeneration_ = NdiFinderService::instance().getGeneration();
    refreshTimer_ = VSTGUI::makeOwned<VSTGUI::CVSTGUITimer>(
        [this](VSTGUI::CVSTGUITimer*) {
            if (!activeEditor_) {
                return;
            }
            const uint64_t gen = NdiFinderService::instance().getGeneration();
            if (gen != lastFinderGeneration_) {
                lastFinderGeneration_ = gen;
                sourceMenuDirty_.store(true, std::memory_order_release);
            }
            if (channelMenuDirty_.exchange(false, std::memory_order_acq_rel)) {
                populateChannelMenu();
                uiDirty_.store(true, std::memory_order_release);
            }
            if (sourceMenuDirty_.exchange(false, std::memory_order_acq_rel)) {
                populateSourceMenu();
                uiDirty_.store(true, std::memory_order_release);
            }
            if (uiDirty_.exchange(false, std::memory_order_acq_rel)) {
                updateLabels();
            }
        },
        100);
}

void NdiInputController::willClose(VSTGUI::VST3Editor* /*editor*/) {
    activeEditor_ = nullptr;
    refreshTimer_ = nullptr;
}

void NdiInputController::viewWillDelete(VSTGUI::CView* view) {
    if (view == sourceMenu_) {
        sourceMenu_->unregisterOptionMenuListener(this);
        sourceMenu_->unregisterViewListener(this);
        sourceMenu_->setListener(nullptr);
        sourceMenu_ = nullptr;
    } else if (view == sourceLabel_) {
        sourceLabel_->unregisterViewListener(this);
        sourceLabel_ = nullptr;
    } else if (view == channelMenu_) {
        channelMenu_->unregisterOptionMenuListener(this);
        channelMenu_->unregisterViewListener(this);
        channelMenu_->setListener(nullptr);
        channelMenu_ = nullptr;
    } else if (view == channelLabel_) {
        channelLabel_->unregisterViewListener(this);
        channelLabel_ = nullptr;
    } else if (view == audioLevelMenu_) {
        audioLevelMenu_->unregisterViewListener(this);
        audioLevelMenu_ = nullptr;
    } else if (view == audioLevelLabel_) {
        audioLevelLabel_->unregisterViewListener(this);
        audioLevelLabel_ = nullptr;
    } else if (view == helpButton_) {
        helpButton_->unregisterViewListener(this);
        helpButton_->setListener(nullptr);
        helpButton_ = nullptr;
    }
}

void NdiInputController::onOptionMenuPrePopup(VSTGUI::COptionMenu* menu) {
    if (menu == sourceMenu_) {
        populateSourceMenu();
    } else if (menu == channelMenu_) {
        populateChannelMenu();
    }
}

void NdiInputController::valueChanged(VSTGUI::CControl* pControl) {
    if (!pControl) {
        return;
    }

    if (pControl == sourceMenu_) {
        const auto idx = static_cast<size_t>(std::max<int32_t>(0, sourceMenu_->getCurrentIndex()));
        if (idx < displayedSourceNames_.size()) {
            {
                std::lock_guard<std::mutex> lock(stateMutex_);
                selectedSourceName_ = displayedSourceNames_[idx];
            }
            updateLabels();
            sendSelectedSourceToProcessor();
        }
    } else if (pControl == channelMenu_) {
        const auto count = getSelectablePresetCount(trackChannels_.load(std::memory_order_relaxed));
        const int32_t idx = std::clamp<int32_t>(channelMenu_->getCurrentIndex(), 0, count - 1);
        const auto norm = plainParamToNormalized(kParamChannel, idx);
        beginEdit(kParamChannel);
        setParamNormalized(kParamChannel, norm);
        performEdit(kParamChannel, norm);
        endEdit(kParamChannel);
        updateLabels();
    } else if (pControl == helpButton_) {
        if (helpButton_->getValueNormalized() > 0.5f) {
            openPluginHelp(kHelpUrl);
        }
    }
}

void NdiInputController::populateSourceMenu() {
    if (!sourceMenu_) {
        return;
    }

    std::string selectedCopy;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        selectedCopy = selectedSourceName_;
    }

    const auto sources = NdiFinderService::instance().getSources();
    sourceMenu_->removeAllEntry();
    displayedSourceNames_.clear();
    displayedSourceUrls_.clear();

    // Index 0: None (disconnected)
    sourceMenu_->addEntry("None");
    displayedSourceNames_.emplace_back("");
    displayedSourceUrls_.emplace_back("");

    int32_t activeIndex = 0;
    for (const auto& src : sources) {
        sourceMenu_->addEntry(src.name.c_str());
        displayedSourceNames_.push_back(src.name);
        displayedSourceUrls_.push_back(src.urlAddress);
        if (!selectedCopy.empty() && src.name == selectedCopy) {
            activeIndex = static_cast<int32_t>(displayedSourceNames_.size() - 1);
        }
    }

    // Keep offline saved source visible in dropdown if not currently discovered.
    if (!selectedCopy.empty() && activeIndex == 0) {
        const std::string offlineLabel = selectedCopy + " (Offline)";
        sourceMenu_->addEntry(offlineLabel.c_str());
        displayedSourceNames_.push_back(selectedCopy);
        displayedSourceUrls_.emplace_back("");
        activeIndex = static_cast<int32_t>(displayedSourceNames_.size() - 1);
    }

    sourceMenu_->setCurrent(activeIndex);
}

void NdiInputController::populateChannelMenu() {
    if (!channelMenu_) {
        return;
    }

    const auto count = getSelectablePresetCount(trackChannels_.load(std::memory_order_relaxed));
    const auto currentPlain = static_cast<int32_t>(
        std::lround(normalizedParamToPlain(kParamChannel, getParamNormalized(kParamChannel))));

    channelMenu_->removeAllEntry();
    for (int32_t i = 0; i < count; ++i) {
        channelMenu_->addEntry(getChannelMapping(i).label);
    }

    if (currentPlain >= 0 && currentPlain < count) {
        channelMenu_->setCurrent(currentPlain);
        channelMenu_->setValue(static_cast<float>(currentPlain));
    }
}

void NdiInputController::updateLabels() {
    if (sourceLabel_) {
        std::string selectedCopy;
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            selectedCopy = selectedSourceName_;
        }
        if (selectedCopy.empty()) {
            sourceLabel_->setText("None");
        } else {
            sourceLabel_->setText(selectedCopy.c_str());
        }
        sourceLabel_->invalid();
    }

    if (channelLabel_) {
        const auto chanIdx = static_cast<int32_t>(
            std::lround(normalizedParamToPlain(kParamChannel, getParamNormalized(kParamChannel))));
        channelLabel_->setText(getChannelMapping(chanIdx).label);
        channelLabel_->invalid();
        if (channelMenu_ && chanIdx >= 0 && chanIdx < channelMenu_->getNbEntries()) {
            channelMenu_->setCurrent(chanIdx);
            channelMenu_->setValue(static_cast<float>(chanIdx));
        }
    }

    if (audioLevelLabel_) {
        const auto levelIdx = static_cast<int32_t>(
            std::lround(normalizedParamToPlain(kParamAudioLevel, getParamNormalized(kParamAudioLevel))));
        audioLevelLabel_->setText(getInputAudioLevelLabel(levelIdx));
        audioLevelLabel_->invalid();
    }
}

void NdiInputController::sendSelectedSourceToProcessor() {
    std::string selectedCopy;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        selectedCopy = selectedSourceName_;
    }
    if (auto msg = Steinberg::owned(allocateMessage())) {
        msg->setMessageID("SelectNdiSource");
        const auto u16Name = Steinberg::Vst::StringConvert::convert(selectedCopy);
        msg->getAttributes()->setString("name", Steinberg::Vst::toTChar(u16Name));

        std::string url;
        NdiFinderService::instance().findSourceUrl(selectedCopy, url);
        const auto u16Url = Steinberg::Vst::StringConvert::convert(url);
        msg->getAttributes()->setString("url", Steinberg::Vst::toTChar(u16Url));

        sendMessage(msg);
    }
}

} // namespace ndi_vst::input
