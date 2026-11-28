# TRIVET: Loopblade's copy

juce_add_plugin(Trivet
    COMPANY_NAME "Homebrew"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    PLUGIN_MANUFACTURER_CODE Hmbr
    PLUGIN_CODE Trvt
    FORMATS VST3 Standalone
    MICROPHONE_PERMISSION_ENABLED TRUE
    PRODUCT_NAME "TRIVET"
    VST3_CATEGORIES Fx EQ Dynamics Reverb)
set(SRC Source/Processor.cpp Source/Analysis.cpp Source/Editor.cpp Source/HostTitle.cpp)
target_sources(Trivet PRIVATE ${SRC})
target_compile_definitions(Trivet PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(Trivet PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)

juce_add_console_app(TrivetTest PRODUCT_NAME "TrivetTest")
target_sources(TrivetTest PRIVATE Source/Test.cpp ${SRC})
target_compile_definitions(TrivetTest PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(TrivetTest PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)

juce_add_console_app(TrivetHost PRODUCT_NAME "TrivetHost")
target_sources(TrivetHost PRIVATE Source/HostCheck.cpp)
target_compile_definitions(TrivetHost PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(TrivetHost PRIVATE juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)

# ---- the Loopblade look
target_compile_definitions(Trivet PRIVATE LB_SKIN_HUE=0.58f LB_SKIN_LIGHT=1)
target_compile_definitions(TrivetTest PRIVATE LB_SKIN_HUE=0.58f LB_SKIN_LIGHT=1)
juce_add_console_app(TrivetShot PRODUCT_NAME "TrivetShot")
target_sources(TrivetShot PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../Common/ShotMain.cpp ${SRC})
target_compile_definitions(TrivetShot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 SHOT_HEADER="Processor.h" SHOT_PROC=TrivetProcessor LB_SKIN_HUE=0.58f LB_SKIN_LIGHT=1)
target_include_directories(TrivetShot PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
target_link_libraries(TrivetShot PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)