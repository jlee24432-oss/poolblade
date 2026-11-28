// Libraries of songs and playlists: a rekordbox collection, a USB drive made for CD players, and what is written for others.
// Drives are read and added to; what rekordbox put on one is never changed.
#pragma once
#include "Core/Rekordbox.h"
#include <atomic>
#include <functional>

namespace lb
{
struct DjSong : RekordboxSong
{
    juce::String title, artist, analysis;      // analysis: the file with its beats and cues, on a drive
    juce::int64 size = 0;
    double seconds = 0;
};
struct DjList
{
    juce::String name;           // with its folders: "House/Deep"
    std::vector<int> songs;      // indices
};
struct DjLibrary
{
    juce::String name;
    juce::File root;
    std::vector<DjSong> songs;
    std::vector<DjList> lists;
    juce::String problem;      // why there is nothing, if there is nothing
};
DjLibrary readCollection (const juce::File& xml);
DjLibrary readDrive (const juce::File& root);             // for a CD player, or just a drive with songs; slow
bool readAnalysis (const juce::File& root, DjSong&);      // beats and hot cues of one song

// ---- for a drive, and for rekordbox
struct OutList
{
    juce::String name;
    std::vector<DjSong> songs;
};
struct OutResult
{
    int copied = 0, already = 0, missing = 0, lists = 0;
    juce::int64 bytes = 0;
    juce::String problem;
};
juce::int64 bytesToCopy (const juce::File& root, const std::vector<OutList>&);
// Songs into Loopblade\Music, playlists into Loopblade\Playlists, and a collection rekordbox can import. Nothing is deleted.
OutResult writeDrive (const juce::File& root, const std::vector<OutList>&, std::atomic<float>& progress, const std::atomic<bool>& stop);
bool writeCollection (const juce::File& xml, const std::vector<OutList>&);
bool writeM3u (const juce::File&, const OutList&, const std::function<juce::String (const DjSong&)>& place);
std::vector<juce::String> readM3u (const juce::File&);      // full paths
}