#pragma once
#include <juce_core/juce_core.h>
#include <memory>
#include <vector>

namespace p12
{
// Indexes the user's sample folders in the background and categorises every file by its name/folders,
// so pads can be refilled with "similar" sounds (kick -> another kick, vocal -> another vocal...).
class SampleLibrary : private juce::Thread
{
public:
    enum Cat { catKick, catSnare, catClap, catHat, catOpenHat, catCymbal, catTom, catPerc, cat808, catBass,
               catChord, catSynth, catVocal, catFx, catDrumLoop, catLoop, catOther, kNumCats };

    static std::shared_ptr<SampleLibrary> getShared();
    ~SampleLibrary() override;

    static int categorize (const juce::String& pathOrName);  // -> Cat
    static const char* catName (int c);

    bool isReady() const { return ready.load(); }
    int size() const;
    juce::Array<juce::File> getRoots() const;
    void addRoot (const juce::File& dir);
    void rescan();

    int packOf (const juce::String& path) const;           // -1 if unknown
    void markUnreadable (const juce::String& path);
    // Random file of category `cat`, preferring `preferPack`, never `exclude`. Empty string if none.
    juce::String pick (int cat, int preferPack, juce::Random& r, const juce::String& exclude) const;

private:
    SampleLibrary();
    void run() override;
    void loadRootsFile();
    void saveRootsFile() const;
    juce::File dataDir() const;

    struct Entry { juce::String path; int cat; int pack; };
    mutable juce::CriticalSection cs;
    std::vector<Entry> entries;
    std::vector<int> byCat[kNumCats];
    juce::StringArray packNames;
    juce::Array<juce::File> roots;
    std::atomic<bool> ready { false };
};
} // namespace p12
