// The Homebrew effects rack of SCRAPCAT, on a track of its own. The effects are in FxRack.cpp, a copy of SCRAPCAT's.
#include "Engine/Device.h"
#include "Engine/FxRack.h"

namespace lb
{
namespace
{
class FxCore final : public Device
{
public:
    FxCore() { setKind (DeviceKind::core); }
    void prepare (double r, int) override
    {
        rack.prepare (r);
        rate = r;
    }
    void reset() override
    {
        rack.reset();
        free = 0;
    }
    void process (juce::AudioBuffer<float>& a, juce::MidiBuffer&, const juce::AudioBuffer<float>*, const ProcessContext& ctx) override
    {
        rackfx::RackState s;
        for (int q = 0; q < rackfx::kSlots; ++q)
        {
            auto& t = s.slot[(size_t) q];
            t.type = juce::jlimit (0, (int) rackfx::kNumEffects - 1, (int) p (q * 4));
            t.amount = p (q * 4 + 1);
            t.a = p (q * 4 + 2);
            t.b = p (q * 4 + 3);
            t.on = t.amount > 0.005f;      // raised from nothing, it begins anew: that is how the ones that are thrown in are played
        }
        const int at = rackfx::kSlots * 4;
        s.in = p (at + 1);
        s.filter = p (at + 2);
        s.width = p (at + 3);
        s.tone = p (at + 4);
        s.mix = p (at + 5);
        s.out = p (at + 6);
        rackfx::Clock c;
        c.bpm = std::max (20.0, ctx.bpm);
        c.running = ctx.playing;
        c.ppq = ctx.playing ? ctx.beat : free;
        rack.process (a.getWritePointer (0), a.getWritePointer (1), a.getNumSamples(), s, p (at), true, 0, c);
        free = std::fmod (c.ppq + a.getNumSamples() * c.bpm / (60 * rate), 64.0);
    }

private:
    rackfx::Rack rack;
    double rate = 48000, free = 0;
};
}

DevicePtr makeFxCore()
{
    return std::make_shared<FxCore>();
}
}
