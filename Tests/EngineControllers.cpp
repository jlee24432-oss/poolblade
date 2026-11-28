// Phase 7: a controller's pads play the channel rack, each pad its own channel at that channel's own pitch, whatever
// channel is selected; keys still play the selected one.
#include "Check.h"

using namespace lb;
using namespace lbtest;

TEST ("controllers: pads play the channel rack, each at its channel's own pitch")
{
    Bench b;
    auto p = emptyProject();
    const Id one = addProbe (p), two = addProbe (p), three = addProbe (p);
    p.channel (one)->rootKey = 36;
    p.channel (two)->rootKey = 48;
    p.channel (three)->rootKey = 60;
    const Id d1 = p.channel (one)->inst.id, d2 = p.channel (two)->inst.id, d3 = p.channel (three)->inst.id;
    validate (p);
    b.engine.sync (p);
    b.engine.setFocus (three);      // the selected channel is the third
    b.run (512);
    // the second pad: the second channel, at its pitch, as hard as it was hit
    b.engine.padIn (1, juce::MidiMessage::noteOn (10, 37, (juce::uint8) 100));
    b.run (512);
    CHECK (b.probe (d1).hits.empty() && b.probe (d3).hits.empty());
    CHECK (b.probe (d2).hits.size() == 1 && b.probe (d2).hits[0].key == 48 && b.probe (d2).hits[0].velocity == 100 && b.probe (d2).hits[0].on);
    b.engine.padIn (1, juce::MidiMessage::noteOff (10, 37));
    b.run (512);
    CHECK (b.probe (d2).hits.size() == 2 && b.probe (d2).hits[1].key == 48 && ! b.probe (d2).hits[1].on);
    // the first pad, and a pad with no channel of its own
    b.engine.padIn (0, juce::MidiMessage::noteOn (10, 36, (juce::uint8) 90));
    b.engine.padIn (7, juce::MidiMessage::noteOn (10, 43, (juce::uint8) 90));
    b.run (512);
    CHECK (b.probe (d1).hits.size() == 1 && b.probe (d1).hits[0].key == 36 && b.probe (d1).hits[0].velocity == 90);
    CHECK (b.probe (d3).hits.empty());
    // keys still play the selected channel, at the key played
    b.engine.midiIn (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 80));
    b.run (512);
    CHECK (b.probe (d3).hits.size() == 1 && b.probe (d3).hits[0].key == 64);
    // what a pad played is told to the window as that channel's note, so recording and the rack's lights see it
    int seen = 0;
    PlayedNote n;
    while (b.engine.nextPlayed (n)) seen += n.channel == two && n.key == 48 && n.velocity > 0;
    CHECK_EQ (seen, 1);
}
