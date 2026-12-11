#include "GainController.h"
#include "GuikVst3PlugView.h"
#include "pluginterfaces/base/ibstream.h"

const FUID GainController::uid(INLINE_UID(0xd023184f, 0x04ce47fd, 0x9d1b244e, 0x36888903));

tresult PLUGIN_API GainController::initialize(FUnknown* context) {
    tresult result = EditController::initialize(context);
    if (result != kResultOk) return result;

    parameters.addParameter(STR16("Gain"), STR16("x"), 0, 1.0, Vst::ParameterInfo::kCanAutomate, 0);
    return kResultOk;
}

tresult PLUGIN_API GainController::setComponentState(IBStream* state) {
    if (!state) return kResultFalse;
    double savedGain = 1.0;
    if (state->read(&savedGain, sizeof(double)) == kResultOk) {
        setParamNormalized(0, savedGain);
    }
    return kResultOk;
}

IPlugView* PLUGIN_API GainController::createView(FIDString name) {
    if (FIDStringsEqual(name, Vst::ViewType::kEditor)) {
        return new ds::plugins::GuikGenericFxView(
            this, "GAIN", "GAUDERIO DSP • UTILITY",
            {
                {0, "Output Gain", "x", 0.0, 1.0, 1.0, false, 2},
            });
    }
    return nullptr;
}
