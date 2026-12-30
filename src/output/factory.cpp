#include "output/cids.h"
#include "output/controller.h"
#include "output/processor.h"
#include "output/version.h"

#include "public.sdk/source/main/pluginfactory.h"

using namespace Steinberg::Vst;
using namespace ndi_vst::output;

BEGIN_FACTORY_DEF(stringCompanyName, stringCompanyWeb, stringCompanyEmail)

    DEF_CLASS2(INLINE_UID_FROM_FUID(kProcessorUID),
               PClassInfo::kManyInstances,
               kVstAudioEffectClass,
               stringPluginName,
               Vst::kDistributable,
               NDIOutputVST3Category,
               FULL_VERSION_STR,
               kVstVersionString,
               NdiOutputProcessor::createInstance)

    DEF_CLASS2(INLINE_UID_FROM_FUID(kControllerUID),
               PClassInfo::kManyInstances,
               kVstComponentControllerClass,
               stringPluginName "Controller",
               0,
               "",
               FULL_VERSION_STR,
               kVstVersionString,
               NdiOutputController::createInstance)

END_FACTORY
