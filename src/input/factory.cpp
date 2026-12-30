#include "input/cids.h"
#include "input/controller.h"
#include "input/processor.h"
#include "input/version.h"

#include "public.sdk/source/main/pluginfactory.h"

using namespace Steinberg::Vst;
using namespace ndi_vst::input;

BEGIN_FACTORY_DEF(stringCompanyName, stringCompanyWeb, stringCompanyEmail)

    DEF_CLASS2(INLINE_UID_FROM_FUID(kProcessorUID),
               PClassInfo::kManyInstances,
               kVstAudioEffectClass,
               stringPluginName,
               Vst::kDistributable,
               NDIInputVST3Category,
               FULL_VERSION_STR,
               kVstVersionString,
               NdiInputProcessor::createInstance)

    DEF_CLASS2(INLINE_UID_FROM_FUID(kControllerUID),
               PClassInfo::kManyInstances,
               kVstComponentControllerClass,
               stringPluginName "Controller",
               0,
               "",
               FULL_VERSION_STR,
               kVstVersionString,
               NdiInputController::createInstance)

END_FACTORY
