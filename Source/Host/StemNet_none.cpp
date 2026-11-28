// Host/StemNet.h with no system behind it: no network can be run, and opening one says so.
#include "Host/StemNet.h"

namespace lb
{
struct StemNet::Impl
{
};

StemNet::StemNet (const juce::File&, bool, std::vector<int64_t>, size_t) { throw StemNetError { "Splitting a song into stems is not on this system yet." }; }
StemNet::~StemNet() = default;
void StemNet::run (const std::vector<float>&, std::vector<float>&) {}

StemNetThread::StemNetThread() { mine = false; }
StemNetThread::~StemNetThread() = default;
}
