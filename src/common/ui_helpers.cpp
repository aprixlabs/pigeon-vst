#include "common/ui_helpers.h"

#include "public.sdk/source/common/openurl.h"

namespace ndi_vst {

void openPluginHelp(const std::string& helpUrl) {
    Steinberg::openURLInDefaultApplication(helpUrl.c_str());
}

} // namespace ndi_vst
