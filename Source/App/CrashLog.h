// When Loopblade itself crashes: a short report anyone can read, and a minidump for a debugger, written where it happened.
// Both stay on this computer, in <data folder>/Crash reports; nothing is ever sent anywhere. The next start says so and
// shows where they are. Beside them, "Loopblade log.txt" keeps a line for each thing worth knowing afterwards.
#pragma once
#include <juce_core/juce_core.h>
#include <vector>

namespace lb::crash
{
// Once, first thing, on the message thread.
void install (const juce::File& folder, const juce::String& version);
bool installed();
void keepWatching();      // now and then: a plug-in may have put its own crash handler in Loopblade's place
juce::File folder();
juce::File logFile();

// One line of what Loopblade is doing (opened a song, a plug-in crashed...): kept in memory for the report, and written
// to the log file. Any thread but the audio thread.
void note (const juce::String& what);

struct Report
{
    juce::File text, dump;
    juce::Time at;
    juce::String what;      // what happened and where, in a line
};
std::vector<Report> reports (const juce::File& folder);      // newest first
juce::String summaryOf (const juce::File& text);              // the "What:" and "Where:" lines of a report

// For the test: crashes on purpose. 1 a bad pointer here, 2 a bad pointer on another thread, 3 an exception nothing
// catches, 4 std::terminate, 5 a stack overflow.
[[noreturn]] void crashOnPurpose (int how);
}
