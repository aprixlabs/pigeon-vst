#include "common/ndi_editor.h"
#include "common/linux_runloop_support.h"

#include "vstgui/lib/ccolor.h"
#include "vstgui/lib/cfont.h"
#include "vstgui/lib/cframe.h"
#include "vstgui/lib/platform/common/genericoptionmenu.h"
#include "vstgui/lib/platform/iplatformframe.h"

namespace ndi_vst {

NdiVST3Editor::NdiVST3Editor(
    Steinberg::Vst::EditController* controller,
    VSTGUI::UTF8StringPtr templateName,
    VSTGUI::UTF8StringPtr xmlFile)
    : VST3Editor(controller, templateName, xmlFile) {}

Steinberg::tresult PLUGIN_API NdiVST3Editor::setFrame(Steinberg::IPlugFrame* frame) {
    if (!frame && plugFrame) {
        releaseFrameRunLoopIfIdle(plugFrame);
    }
    return VST3Editor::setFrame(frame);
}

Steinberg::tresult PLUGIN_API NdiVST3Editor::canResize() {
    // Fixed-size bitmap UI: tell hosts not to expose a resizable window frame.
    return Steinberg::kResultFalse;
}

bool PLUGIN_API NdiVST3Editor::open(void* parent, const VSTGUI::PlatformType& type) {
    if (plugFrame) {
        ensureRunLoopFromFrame(plugFrame);
    }
    if (!VST3Editor::open(parent, type)) {
        return false;
    }
    if (auto* cFrame = getFrame()) {
        if (auto* platformFrame = cFrame->getPlatformFrame()) {
            VSTGUI::GenericOptionMenuTheme theme;
            theme.font = VSTGUI::makeOwned<VSTGUI::CFontDesc>("Noto Sans", 14);
            theme.backgroundColor = VSTGUI::MakeCColor(0x2A, 0x30, 0x40, 252);
            theme.selectedBackgroundColor = VSTGUI::MakeCColor(0x43, 0x4D, 0x66, 255);
            theme.textColor = VSTGUI::MakeCColor(0xE6, 0xE9, 0xF0, 255);
            theme.selectedTextColor = VSTGUI::MakeCColor(0xFF, 0xFF, 0xFF, 255);
            theme.disabledTextColor = VSTGUI::MakeCColor(0x7D, 0x85, 0x99, 255);
            theme.titleTextColor = VSTGUI::MakeCColor(0x9A, 0xA3, 0xB5, 255);
            theme.separatorColor = VSTGUI::MakeCColor(0x3D, 0x45, 0x59, 255);
            platformFrame->setupGenericOptionMenu(true, &theme);
        }
    }
    return true;
}

void PLUGIN_API NdiVST3Editor::close() {
    auto prevFrame = plugFrame;
    VST3Editor::close();
    if (!frame && prevFrame) {
        releaseFrameRunLoopIfIdle(prevFrame.get());
    }
}

} // namespace ndi_vst
