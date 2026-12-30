#pragma once

#include "pluginterfaces/base/funknown.h"

namespace ndi_vst {

// Ensures VSTGUI's Linux platform RunLoop is initialized from either hostContext
// (IPluginFactory3::setHostContext) or plugFrame (IPlugView::setFrame) before
// X11::Frame::Frame() invokes X11::RunLoop::init().
bool ensureRunLoopFromFrame(Steinberg::FUnknown* plugFrame);

// Releases a plugFrame-derived RunLoop once no event/timer handlers remain
// active, avoiding calls into a destroyed host IPlugFrame during module exit.
void releaseFrameRunLoopIfIdle(Steinberg::FUnknown* plugFrame);

} // namespace ndi_vst
