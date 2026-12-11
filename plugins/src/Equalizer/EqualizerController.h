#pragma once
#include "public.sdk/source/vst/vsteditcontroller.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

class EqualizerController : public EditController {
public:
    EqualizerController() = default;
    ~EqualizerController() override = default;

    static FUnknown* createInstance(void* /*context*/) { return (IEditController*)new EqualizerController; }

    tresult PLUGIN_API initialize(FUnknown* context) override;
    tresult PLUGIN_API setComponentState(IBStream* state) override;
    IPlugView* PLUGIN_API createView(FIDString name) override;

    static const FUID uid;
};
