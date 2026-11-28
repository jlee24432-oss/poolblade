# Loopblade's own copies of the seven Homebrew plug-ins. The originals in Dev\KO133, Dev\ScrapCat and Dev\Trivet,
# and the ones installed for Live, are not touched: these are built only into Loopblade's Homebrew folder.
cmake_minimum_required(VERSION 3.22)
project(LoopbladeHomebrew VERSION 3.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# the same JUCE the originals use, only read
set(HOMEBREW_JUCE "${CMAKE_CURRENT_LIST_DIR}/../../KO133/deps/JUCE-8.0.4" CACHE PATH "JUCE 8.0.4")
add_subdirectory(${HOMEBREW_JUCE} JUCE)

# what every copy shares: the Loopblade look and the link to it
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/Common)

add_subdirectory(KO133)
add_subdirectory(ScrapCat)
add_subdirectory(Trivet)
