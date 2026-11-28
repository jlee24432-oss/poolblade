cmake_minimum_required(VERSION 3.22)
project(Loopblade VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# JUCE 8.0.4: beside this folder here; anywhere else with -DLB_JUCE=<its folder> (the friends' package carries its source)
set(LB_JUCE "${CMAKE_SOURCE_DIR}/../KO133/deps/JUCE-8.0.4" CACHE PATH "JUCE 8.0.4")
add_subdirectory(${LB_JUCE} JUCE EXCLUDE_FROM_ALL)

# ---- JUCE, compiled once and shared by the application and every test
add_library(lb_juce STATIC)
target_link_libraries(lb_juce PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_osc juce::juce_recommended_config_flags)
target_compile_definitions(lb_juce
    PUBLIC
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1 JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_WASAPI=1 JUCE_DIRECTSOUND=1 JUCE_USE_WINDOWS_MEDIA_FORMAT=1
        JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_APPLICATION_NAME_STRING="Loopblade"
        JUCE_APPLICATION_VERSION_STRING="1.0.0" JUCE_STRICT_REFCOUNTEDPOINTER=1 JUCE_VST3_CAN_REPLACE_VST2=0
        NOMINMAX=1 _CRT_SECURE_NO_WARNINGS=1
    INTERFACE $<TARGET_PROPERTY:lb_juce,COMPILE_DEFINITIONS>)
target_include_directories(lb_juce SYSTEM INTERFACE $<TARGET_PROPERTY:lb_juce,INCLUDE_DIRECTORIES>)

# ASIO needs Steinberg's own files: put their SDK in deps/asiosdk and configure again. The build for friends leaves it out
# (-DLB_WITH_ASIO=OFF): Windows' own exclusive and low-latency modes remain.
option(LB_WITH_ASIO "Build with Steinberg's ASIO SDK when it is in deps/asiosdk" ON)
set(ASIO_SDK "${CMAKE_SOURCE_DIR}/deps/asiosdk")
if(LB_WITH_ASIO AND EXISTS "${ASIO_SDK}/common/iasiodrv.h")
    target_compile_definitions(lb_juce PUBLIC JUCE_ASIO=1)
    target_include_directories(lb_juce PRIVATE "${ASIO_SDK}/common")
else()
    target_compile_definitions(lb_juce PUBLIC JUCE_ASIO=0)
endif()

# ---- the engine: model, sequencing, DSP, plug-in hosting. No windows.
file(GLOB LB_CORE CONFIGURE_DEPENDS Source/Core/*.cpp Source/Engine/*.cpp Source/Host/*.cpp)
file(GLOB LB_APP CONFIGURE_DEPENDS Source/App/*.cpp Source/Social/*.cpp)
if(APPLE)
    file(GLOB LB_CORE_MM CONFIGURE_DEPENDS Source/Core/*.mm Source/Engine/*.mm Source/Host/*.mm)
    file(GLOB LB_APP_MM CONFIGURE_DEPENDS Source/App/*.mm Source/Social/*.mm)
    list(APPEND LB_CORE ${LB_CORE_MM})
    list(APPEND LB_APP ${LB_APP_MM})
endif()
list(FILTER LB_APP EXCLUDE REGEX "Main\\.cpp$")
# What is asked of the system directly lives in files named for the system: Name_win.cpp here, Name_mac.mm or
# Name_posix.cpp elsewhere (docs/MAC_PORT_PLAN.md). Each build takes only its own. Name_none.cpp is a stand-in that asks
# no system for anything: it is what a system gets until it has a file of its own, and -DLB_NO_SYSTEM=ON builds with all
# of them on Windows, to prove that they are complete.
option(LB_NO_SYSTEM "Build with the stand-ins (Name_none.cpp) in place of this system's own files" OFF)
foreach(LIST LB_CORE LB_APP)
    if(WIN32 AND NOT LB_NO_SYSTEM)
        list(FILTER ${LIST} EXCLUDE REGEX "_(mac|posix|none)\\.(cpp|mm)$")
    elseif(WIN32)
        list(FILTER ${LIST} EXCLUDE REGEX "_(win|mac|posix)\\.(cpp|mm)$")
    else()
        list(FILTER ${LIST} EXCLUDE REGEX "_win\\.cpp$")
        # a stand-in steps aside for the system's own file of the same name
        set(KEPT ${${LIST}})
        foreach(FILE ${${LIST}})
            if(FILE MATCHES "^(.*)_none\\.cpp$")
                if(EXISTS "${CMAKE_MATCH_1}_mac.mm" OR EXISTS "${CMAKE_MATCH_1}_mac.cpp" OR EXISTS "${CMAKE_MATCH_1}_posix.cpp")
                    list(REMOVE_ITEM KEPT "${FILE}")
                endif()
            endif()
        endforeach()
        set(${LIST} ${KEPT})
    endif()
endforeach()
if(MSVC)
    set(LB_WARN /W4 /WX /permissive- /utf-8 /bigobj /external:W0 /wd4324)
    # two switches only Microsoft's own compiler knows; Clang in its Microsoft dress (clang-cl) refuses them
    if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        list(APPEND LB_WARN /Zc:preprocessor /MP)
    else()
        # leaving the later fields of a plain struct to their defaults is how the code is written
        list(APPEND LB_WARN -Wno-missing-field-initializers)
    endif()
    # symbols in every build, so a crash report can name the functions (App/CrashLog); the code is optimised the same
    list(APPEND LB_WARN /Z7)
else()
    set(LB_WARN -Wall -Wextra -Werror -Wno-missing-field-initializers -g)
endif()

add_library(lb_engine STATIC ${LB_CORE})
target_include_directories(lb_engine PUBLIC Source)
target_include_directories(lb_engine SYSTEM PRIVATE ${LB_JUCE}/modules/juce_audio_processors/format_types/VST3_SDK)
target_link_libraries(lb_engine PUBLIC lb_juce)
if(EXISTS "${CMAKE_SOURCE_DIR}/deps/sse2neon/sse2neon.h")
    target_include_directories(lb_engine SYSTEM PUBLIC deps/sse2neon)      # Engine/Simd.h, on ARM
endif()
if(APPLE)
    # Engine/MediaEncoder_mac.cpp: M4A by Apple's AudioToolbox. Apple has no MP3 encoder, so LAME writes MP3 when it is
    # there (brew install lame, then configure again); without it MP3 is refused in plain words and the rest works.
    target_link_libraries(lb_engine PUBLIC "-framework AudioToolbox")
    find_path(LB_LAME_INCLUDE lame/lame.h HINTS /opt/homebrew/include /usr/local/include)
    # Homebrew's LAME can also read MP3, through mpg123, so built in whole it needs that library beside it. Both built
    # in when both are there as .a files; otherwise LAME as a shared library, which brings its own.
    find_library(LB_LAME_STATIC libmp3lame.a HINTS /opt/homebrew/lib /usr/local/lib)
    find_library(LB_MPG123_STATIC libmpg123.a HINTS /opt/homebrew/lib /usr/local/lib)
    if(LB_LAME_STATIC AND LB_MPG123_STATIC)
        set(LB_LAME_LIBRARY ${LB_LAME_STATIC} ${LB_MPG123_STATIC})
    else()
        find_library(LB_LAME_SHARED mp3lame HINTS /opt/homebrew/lib /usr/local/lib)
        set(LB_LAME_LIBRARY ${LB_LAME_SHARED})
    endif()
    if(LB_LAME_INCLUDE AND LB_LAME_LIBRARY)
        message(STATUS "MP3 writing: LAME at ${LB_LAME_LIBRARY}")
        target_compile_definitions(lb_engine PRIVATE LB_WITH_LAME=1)
        target_include_directories(lb_engine SYSTEM PRIVATE ${LB_LAME_INCLUDE})
        target_link_libraries(lb_engine PUBLIC ${LB_LAME_LIBRARY})
    else()
        message(STATUS "MP3 writing: off, LAME was not found")
    endif()
endif()
target_compile_options(lb_engine PRIVATE ${LB_WARN})

add_library(lb_app STATIC ${LB_APP})
target_link_libraries(lb_app PUBLIC lb_engine)
if(WIN32)
    # C++/WinRT, for Bluetooth (App/Bluetooth_win)
    target_include_directories(lb_app SYSTEM PRIVATE "$ENV{WindowsSdkDir}Include/$ENV{WindowsSDKLibVersion}cppwinrt")
endif()
if(APPLE)
    # Social/Crypto_mac.cpp: the keys are Apple's
    target_link_libraries(lb_app PUBLIC "-framework Security")
endif()
target_compile_options(lb_app PRIVATE ${LB_WARN})

# ---- the program
add_executable(Loopblade WIN32 Source/App/Main.cpp)
if(WIN32)
    target_sources(Loopblade PRIVATE Source/App/Loopblade.rc)
endif()
target_link_libraries(Loopblade PRIVATE lb_app)
target_compile_options(Loopblade PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${LB_WARN}>)
# /PDBALTPATH: the program names its symbols file only, not the folder it was built in
if(MSVC)
    target_link_options(Loopblade PRIVATE /DEBUG /OPT:REF /OPT:ICF /INCREMENTAL:NO "/PDBALTPATH:%_PDB%")
endif()

# ---- tests
function(lb_test NAME)
    add_executable(${NAME} ${ARGN})
    target_link_libraries(${NAME} PRIVATE lb_app)
    target_compile_options(${NAME} PRIVATE ${LB_WARN})
endfunction()
# a plug-in of our own to test CLAP hosting with
add_library(ClapTest MODULE Tests/ClapTestPlugin.cpp)
target_include_directories(ClapTest PRIVATE Source)
target_compile_options(ClapTest PRIVATE ${LB_WARN} $<$<CXX_COMPILER_ID:MSVC>:/wd4702>)
set_target_properties(ClapTest PROPERTIES OUTPUT_NAME "LoopbladeTest" SUFFIX ".clap" PREFIX "" LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/ClapTest")
file(GLOB ENGINE_TESTS CONFIGURE_DEPENDS Tests/Engine*.cpp)
if(ENGINE_TESTS)
    lb_test(EngineTest ${ENGINE_TESTS})
    if(WIN32)
        target_link_libraries(EngineTest PRIVATE dbghelp)
    endif()
    target_include_directories(EngineTest SYSTEM PRIVATE deps/clap/include)
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/Tests/HostTest.cpp")
    lb_test(HostTest Tests/HostTest.cpp)
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/Tests/WindowTest.cpp")
    lb_test(WindowTest Tests/WindowTest.cpp)
endif()


