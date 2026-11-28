# SCRAPCAT: Loopblade's copy

# ---- sources
set(ENGINE
    Source/Chords.cpp
    Source/Controls.cpp
    Source/Effects.cpp
    Source/Patterns.cpp
    Source/Processor.cpp
    Source/Sampler.cpp
    Source/SongAnalysis.cpp
    Source/SongLibrary.cpp
    Source/StemNet.cpp
    Source/Synth.cpp)
set(WINDOW
    Source/Editor.cpp
    Source/EditorMenus.cpp
    Source/EditorPages.cpp
    Source/EditorPaint.cpp
    Source/Skin.cpp)
# only the stem engine uses AVX2, and only after checking that the processor has it
if(MSVC)
    set_source_files_properties(Source/StemNet.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2;/fp:fast")
elseif(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
    # on ARM the file compiles to "not offered" and needs no switches; a build for both kinds of Mac at once is not catered for
    set_source_files_properties(Source/StemNet.cpp PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma;-ffast-math")
endif()

juce_add_binary_data(ScrapCatData SOURCES
    Assets/cat.png
    Assets/knob.png
    Assets/panel_deck.jpg
    Assets/panel_fx.jpg
    Assets/panel_ripper.jpg)

# ---- the plugin
juce_add_plugin(ScrapCat
    COMPANY_NAME "Homebrew"
    PLUGIN_MANUFACTURER_CODE Hmbr
    PLUGIN_CODE ScCt
    PRODUCT_NAME "SCRAPCAT"
    FORMATS VST3 Standalone
    VST3_CATEGORIES Instrument Synth
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE)
target_sources(ScrapCat PRIVATE ${ENGINE} ${WINDOW})
target_compile_definitions(ScrapCat PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(ScrapCat
    PRIVATE ScrapCatData juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# the stem model is too big to compile in: it travels in the bundle's Resources folder
set(STEM_MODEL "${CMAKE_CURRENT_LIST_DIR}/../../../ScrapCat/Model/stems.bin")      # only read
if(EXISTS "${STEM_MODEL}")
    add_custom_command(TARGET ScrapCat_VST3 POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${STEM_MODEL}" "$<TARGET_FILE_DIR:ScrapCat_VST3>/../Resources/stems.bin")
    add_custom_command(TARGET ScrapCat_Standalone POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${STEM_MODEL}" "$<TARGET_FILE_DIR:ScrapCat_Standalone>/stems.bin")
else()
    message(WARNING "Model/stems.bin is missing: the plugin will not split stems")
endif()

# ---- tests and tools
function(scrapcat_tool NAME)
    juce_add_console_app(${NAME} PRODUCT_NAME "${NAME}")
    target_sources(${NAME} PRIVATE ${ARGN})
    target_compile_definitions(${NAME} PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1)
    target_link_libraries(${NAME}
        PRIVATE juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endfunction()

scrapcat_tool(ScrapCatEngineTest Tests/EngineTest.cpp ${ENGINE})
target_compile_definitions(ScrapCatEngineTest PRIVATE ENGINE_ONLY=1)
scrapcat_tool(ScrapCatWindowTest Tests/WindowTest.cpp ${ENGINE} ${WINDOW})
target_link_libraries(ScrapCatWindowTest PRIVATE ScrapCatData)
scrapcat_tool(ScrapCatHostTest Tests/HostTest.cpp)
scrapcat_tool(ScrapCatStemTest Tests/StemTest.cpp Source/StemNet.cpp)
scrapcat_tool(ScrapCatSongTest Tests/SongTest.cpp Source/SongAnalysis.cpp)

# ---- the Loopblade look
target_compile_definitions(ScrapCat PRIVATE LB_SKIN_HUE=0.9f)
target_compile_definitions(ScrapCatWindowTest PRIVATE LB_SKIN_HUE=0.9f)
juce_add_console_app(ScrapCatShot PRODUCT_NAME "ScrapCatShot")
target_sources(ScrapCatShot PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../Common/ShotMain.cpp ${ENGINE} ${WINDOW})
target_compile_definitions(ScrapCatShot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 SHOT_HEADER="Processor.h" SHOT_PROC=ScrapCatProcessor LB_SKIN_HUE=0.9f)
target_include_directories(ScrapCatShot PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
target_link_libraries(ScrapCatShot PRIVATE ScrapCatData juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)