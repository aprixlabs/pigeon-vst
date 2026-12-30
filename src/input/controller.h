#pragma once

#include "public.sdk/source/vst/vsteditcontroller.h"
#include "vstgui/lib/controls/cbuttons.h"
#include "vstgui/lib/controls/ccontrol.h"
#include "vstgui/lib/controls/coptionmenu.h"
#include "vstgui/lib/controls/ctextlabel.h"
#include "vstgui/lib/controls/ioptionmenulistener.h"
#include "vstgui/lib/cvstguitimer.h"
#include "vstgui/lib/iviewlistener.h"
#include "vstgui/plugin-bindings/vst3editor.h"

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace ndi_vst::input {

class NdiInputController : public Steinberg::Vst::EditControllerEx1,
                           public VSTGUI::VST3EditorDelegate,
                           public VSTGUI::IControlListener,
                           public VSTGUI::OptionMenuListenerAdapter,
                           public VSTGUI::ViewListenerAdapter {
public:
    static Steinberg::FUnknown* createInstance(void* /*context*/) {
        return static_cast<Steinberg::Vst::IEditController*>(new NdiInputController);
    }

    // IPluginBase
    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API terminate() SMTG_OVERRIDE;

    // EditController
    Steinberg::tresult PLUGIN_API setComponentState(Steinberg::IBStream* state) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream* state) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API getState(Steinberg::IBStream* state) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API setParamNormalized(
        Steinberg::Vst::ParamID tag,
        Steinberg::Vst::ParamValue value) SMTG_OVERRIDE;
    Steinberg::IPlugView* PLUGIN_API createView(Steinberg::FIDString name) SMTG_OVERRIDE;

    // ComponentBase
    Steinberg::tresult PLUGIN_API notify(Steinberg::Vst::IMessage* message) SMTG_OVERRIDE;

    // VST3EditorDelegate
    VSTGUI::CView* verifyView(
        VSTGUI::CView* view,
        const VSTGUI::UIAttributes& attributes,
        const VSTGUI::IUIDescription* description,
        VSTGUI::VST3Editor* editor) SMTG_OVERRIDE;
    void didOpen(VSTGUI::VST3Editor* editor) SMTG_OVERRIDE;
    void willClose(VSTGUI::VST3Editor* editor) SMTG_OVERRIDE;
    bool isPrivateParameter(const Steinberg::Vst::ParamID paramID) SMTG_OVERRIDE;

    // IControlListener (for UI-only controls: NdiSource menu, HelpButton)
    void valueChanged(VSTGUI::CControl* pControl) SMTG_OVERRIDE;

    // OptionMenuListenerAdapter
    void onOptionMenuPrePopup(VSTGUI::COptionMenu* menu) SMTG_OVERRIDE;

    // ViewListenerAdapter
    void viewWillDelete(VSTGUI::CView* view) SMTG_OVERRIDE;

    DELEGATE_REFCOUNT(EditControllerEx1)
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID iid, void** obj) SMTG_OVERRIDE;

private:
    void populateSourceMenu();
    void populateChannelMenu();
    void updateLabels();
    void sendSelectedSourceToProcessor();

    std::atomic<bool> uiDirty_{false};
    std::atomic<bool> channelMenuDirty_{false};
    std::atomic<bool> sourceMenuDirty_{false};
    bool finderAcquired_ = false;
    std::atomic<Steinberg::int32> trackChannels_{2};
    mutable std::mutex stateMutex_;
    std::string selectedSourceName_;
    std::vector<std::string> displayedSourceNames_;
    std::vector<std::string> displayedSourceUrls_;

    VSTGUI::VST3Editor* activeEditor_ = nullptr;
    VSTGUI::COptionMenu* sourceMenu_ = nullptr;
    VSTGUI::CTextLabel* sourceLabel_ = nullptr;
    VSTGUI::COptionMenu* channelMenu_ = nullptr;
    VSTGUI::CTextLabel* channelLabel_ = nullptr;
    VSTGUI::COptionMenu* audioLevelMenu_ = nullptr;
    VSTGUI::CTextLabel* audioLevelLabel_ = nullptr;
    VSTGUI::CTextButton* helpButton_ = nullptr;
    VSTGUI::SharedPointer<VSTGUI::CVSTGUITimer> refreshTimer_;
    uint64_t lastFinderGeneration_ = 0;
};

} // namespace ndi_vst::input
