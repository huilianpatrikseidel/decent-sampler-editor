set(PLUGIN_NAME Equalizer)

set(SOURCE_FILES
    EqualizerProcessor.cpp
    EqualizerProcessor.h
    EqualizerController.cpp
    EqualizerController.h
    Biquad.h
    factory.cpp
)

add_sampler_plugin(${PLUGIN_NAME} "${SOURCE_FILES}")
