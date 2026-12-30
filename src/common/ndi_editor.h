#pragma once

#include "vstgui/plugin-bindings/vst3editor.h"

namespace ndi_vst {

// Ensures VSTGUI's Linux RunLoop is registered from IPlugFrame before
// VST3Editor::open() constructs X11::Frame (for hosts like Bitwig that expose
// Steinberg::Linux::IRunLoop via IPlugFrame rather than setHostContext).
class NdiVST3Editor : public VSTGUI::VST3Editor {
public:
    NdiVST3Editor(
        Steinberg::Vst::EditController* controller,
        VSTGUI::UTF8StringPtr templateName,
        VSTGUI::UTF8StringPtr xmlFile);

    Steinberg::tresult PLUGIN_API setFrame(Steinberg::IPlugFrame* frame) SMTG_OVERRIDE;
    Steinberg::tresult PLUGIN_API canResize() SMTG_OVERRIDE;

protected:
    bool PLUGIN_API open(void* parent, const VSTGUI::PlatformType& type) SMTG_OVERRIDE;
    void PLUGIN_API close() SMTG_OVERRIDE;
};

} // namespace ndi_vst
