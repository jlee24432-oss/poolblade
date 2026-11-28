# PUNCH-12, BEAT-8, GRAIN-6, VOICE-4 and AC3D: Loopblade's copies


juce_add_plugin(Punch12
    COMPANY_NAME "Homebrew"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE Hmbr
    PLUGIN_CODE Pn12
    FORMATS VST3 Standalone
    PRODUCT_NAME "PUNCH-12"
    VST3_CATEGORIES Instrument Sampler Drum)

target_sources(Punch12 PRIVATE
    Source/Engine.cpp
    Source/Fx.cpp
    Source/EditorDraw.cpp
    Source/Kit.cpp
    Source/Library.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(Punch12 PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

juce_add_console_app(RenderTest PRODUCT_NAME "RenderTest")
target_sources(RenderTest PRIVATE
    Source/RenderTest.cpp Source/Engine.cpp Source/Fx.cpp Source/EditorDraw.cpp Source/Kit.cpp Source/Library.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(RenderTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(RenderTest PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags)

target_link_libraries(Punch12
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

# ---- BEAT-8: rhythm + bass machine (T-8 style)
juce_add_plugin(Beat8
    COMPANY_NAME "Homebrew"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    PLUGIN_MANUFACTURER_CODE Hmbr
    PLUGIN_CODE Bt8x
    FORMATS VST3 Standalone
    PRODUCT_NAME "BEAT-8"
    VST3_CATEGORIES Instrument Drum)
target_sources(Beat8 PRIVATE Source/Beat8/Beat8Processor.cpp Source/Beat8/Beat8Editor.cpp Source/Engine.cpp Source/Fx.cpp Source/Kit.cpp)
target_compile_definitions(Beat8 PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(Beat8 PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
# ---- GRAIN-6: creative sampler (P-6 style)
juce_add_plugin(Grain6
    COMPANY_NAME "Homebrew"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    PLUGIN_MANUFACTURER_CODE Hmbr
    PLUGIN_CODE Gr6x
    FORMATS VST3 Standalone
    PRODUCT_NAME "GRAIN-6"
    VST3_CATEGORIES Instrument Sampler)
set(GRAIN6_SRC Source/Grain6/Grain6Processor.cpp Source/Grain6/Grain6Editor.cpp Source/Grain6/Grain6Fx.cpp Source/Engine.cpp Source/Fx.cpp Source/Kit.cpp Source/Library.cpp)
target_sources(Grain6 PRIVATE ${GRAIN6_SRC})
target_compile_definitions(Grain6 PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(Grain6 PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
juce_add_console_app(Grain6Test PRODUCT_NAME "Grain6Test")
target_sources(Grain6Test PRIVATE Source/Grain6/Grain6Test.cpp ${GRAIN6_SRC})
target_compile_definitions(Grain6Test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(Grain6Test PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)

# ---- VOICE-4: voice tweaker effect (E-4 style)
juce_add_plugin(Voice4
    COMPANY_NAME "Homebrew"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    PLUGIN_MANUFACTURER_CODE Hmbr
    PLUGIN_CODE Vc4x
    FORMATS VST3 Standalone
    PRODUCT_NAME "VOICE-4"
    VST3_CATEGORIES Fx Pitch Shift)
set(VOICE4_SRC Source/Voice4/Voice4Processor.cpp Source/Voice4/Voice4Editor.cpp Source/Grain6/Grain6Fx.cpp Source/Engine.cpp Source/Fx.cpp)
target_sources(Voice4 PRIVATE ${VOICE4_SRC})
target_compile_definitions(Voice4 PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(Voice4 PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
juce_add_console_app(Voice4Test PRODUCT_NAME "Voice4Test")
target_sources(Voice4Test PRIVATE Source/Voice4/Voice4Test.cpp ${VOICE4_SRC})
target_compile_definitions(Voice4Test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(Voice4Test PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)

# ---- AC3D (was ACID-3): bass line synth (TB-303 style)
juce_add_plugin(Acid3
    COMPANY_NAME "Homebrew"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    PLUGIN_MANUFACTURER_CODE Hmbr
    PLUGIN_CODE Ac3x
    FORMATS VST3 Standalone
    PRODUCT_NAME "AC3D"
    VST3_CATEGORIES Instrument Synth)
set(ACID3_SRC Source/Acid3/Acid3Processor.cpp Source/Acid3/Acid3Editor.cpp Source/Engine.cpp Source/Fx.cpp Source/Kit.cpp Source/Library.cpp)
target_sources(Acid3 PRIVATE ${ACID3_SRC})
target_compile_definitions(Acid3 PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(Acid3 PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
juce_add_console_app(Acid3Test PRODUCT_NAME "Acid3Test")
target_sources(Acid3Test PRIVATE Source/Acid3/Acid3Test.cpp ${ACID3_SRC})
target_compile_definitions(Acid3Test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(Acid3Test PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)

juce_add_console_app(Beat8Test PRODUCT_NAME "Beat8Test")
target_sources(Beat8Test PRIVATE Source/Beat8/Beat8Test.cpp Source/Beat8/Beat8Processor.cpp Source/Beat8/Beat8Editor.cpp Source/Engine.cpp Source/Fx.cpp Source/Kit.cpp)
target_compile_definitions(Beat8Test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(Beat8Test PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)

# ---- the Loopblade look: each one's own light (hue 0..1); PUNCH-12 was drawn light
target_compile_definitions(Punch12 PRIVATE LB_SKIN_HUE=0.52f)
target_compile_definitions(RenderTest PRIVATE LB_SKIN_HUE=0.52f)
target_compile_definitions(Beat8 PRIVATE LB_SKIN_HUE=0.86f)
target_compile_definitions(Beat8Test PRIVATE LB_SKIN_HUE=0.86f)
target_compile_definitions(Grain6 PRIVATE LB_SKIN_HUE=0.43f)
target_compile_definitions(Grain6Test PRIVATE LB_SKIN_HUE=0.43f)
target_compile_definitions(Voice4 PRIVATE LB_SKIN_HUE=0.76f)
target_compile_definitions(Voice4Test PRIVATE LB_SKIN_HUE=0.76f)
target_compile_definitions(Acid3 PRIVATE LB_SKIN_HUE=0.16f)
target_compile_definitions(Acid3Test PRIVATE LB_SKIN_HUE=0.16f)

# pictures of each window, for checking the look
function(homebrew_shot NAME HEADER PROC)
    juce_add_console_app(${NAME} PRODUCT_NAME "${NAME}")
    target_sources(${NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../Common/ShotMain.cpp ${ARGN})
    target_compile_definitions(${NAME} PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 SHOT_HEADER="${HEADER}" SHOT_PROC=${PROC})
    target_include_directories(${NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
    target_link_libraries(${NAME} PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)
endfunction()
homebrew_shot(Punch12Shot PluginProcessor.h Punch12Processor Source/Engine.cpp Source/Fx.cpp Source/EditorDraw.cpp Source/Kit.cpp Source/Library.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(Punch12Shot PRIVATE LB_SKIN_HUE=0.52f)
homebrew_shot(Beat8Shot Beat8/Beat8Processor.h Beat8Processor Source/Beat8/Beat8Processor.cpp Source/Beat8/Beat8Editor.cpp Source/Engine.cpp Source/Fx.cpp Source/Kit.cpp)
target_compile_definitions(Beat8Shot PRIVATE LB_SKIN_HUE=0.86f)
homebrew_shot(Grain6Shot Grain6/Grain6Processor.h Grain6Processor ${GRAIN6_SRC})
target_compile_definitions(Grain6Shot PRIVATE LB_SKIN_HUE=0.43f)
homebrew_shot(Voice4Shot Voice4/Voice4Processor.h Voice4Processor ${VOICE4_SRC})
target_compile_definitions(Voice4Shot PRIVATE LB_SKIN_HUE=0.76f)
homebrew_shot(Acid3Shot Acid3/Acid3Processor.h Acid3Processor ${ACID3_SRC})
target_compile_definitions(Acid3Shot PRIVATE LB_SKIN_HUE=0.16f)