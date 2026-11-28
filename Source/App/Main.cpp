#include "App/MainWindow.h"
#include "App/PluginProcess.h"
#include "Core/Os.h"

namespace lb
{
namespace
{
class Window final : public juce::DocumentWindow
{
public:
    explicit Window (Studio& s) : juce::DocumentWindow ("Loopblade", col::themed (0xff0a0d12), juce::DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new MainComponent (s), true);
        setResizable (true, true);
        setResizeLimits (1000, 640, 6000, 4000);
        centreWithSize (getWidth(), getHeight());
        restoreWindowStateFromString (s.settings.getValue ("window"));
        setVisible (true);
        main().grabKeyboardFocus();
    }
    MainComponent& main() { return *static_cast<MainComponent*> (getContentComponent()); }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    std::function<void()> onFirstFrame;
    void paintOverChildren (juce::Graphics& g) override
    {
        juce::DocumentWindow::paintOverChildren (g);
        // the first time everything in it has been drawn: the window is on the screen
        if (auto f = std::exchange (onFirstFrame, nullptr)) f();
    }
};

class App final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Loopblade"; }
    const juce::String getApplicationVersion() override { return "1.0.0"; }
    bool moreThanOneInstanceAllowed() override { return getCommandLineParameters().contains ("--scan") || getCommandLineParameters().contains ("--plugin-host") || getCommandLineParameters().contains ("--data"); }

    void initialise (const juce::String& line) override
    {
        const auto args = getCommandLineParameterArray();
        int code = 0;
        if (startPluginProcessIfAsked (args)) return;
        if (PluginLibrary::runScanIfAsked (args, code))
        {
            setApplicationReturnValue (code);
            quit();
            return;
        }
        auto data = os::userData().getChildFile ("Homebrew").getChildFile ("Loopblade");
        if (const int at = args.indexOf ("--data"); at >= 0 && at + 1 < args.size()) data = juce::File (args[at + 1].unquoted());
        // first of all, so that whatever goes wrong from here on is written down
        crash::install (data.getChildFile ("Crash reports"), getApplicationVersion());
        perf::startStep ("loading the program");
        // hidden, for tests: crash on purpose once the window is up, or close as soon as it has started
        const int crashHow = args.indexOf ("--test-crash") >= 0 ? juce::jmax (1, args[args.indexOf ("--test-crash") + 1].getIntValue()) : 0;
        quitWhenStarted = args.contains ("--quit-after-start");
        studio = std::make_unique<Studio> (data, juce::File::getSpecialLocation (juce::File::currentExecutableFile), ! args.contains ("--silent"));
        perf::startStep ("Studio");
        auto& s = studio->settings;
        auto& t = theme();
        t.accent = s.getIntValue ("accent");
        t.textScale = juce::jlimit (0.8f, 1.6f, (float) s.getDoubleValue ("textScale", 1));
        t.highContrast = s.getBoolValue ("highContrast");
        t.reduceMotion = s.getBoolValue ("reduceMotion");
        t.darkMode = s.getBoolValue ("dark2", true);
        t.boldText = s.getBoolValue ("boldText");
        t.focusWidth = juce::jlimit (1.5f, 8.0f, (float) s.getDoubleValue ("focusWidth", 2.5));
        t.glossiness = juce::jlimit (0.0f, 1.0f, (float) s.getDoubleValue ("glossiness", 1));
        applyTheme();
        juce::Desktop::getInstance().setGlobalScaleFactor (juce::jlimit (0.7f, 2.0f, (float) s.getDoubleValue ("uiScale", 1)));
        window = std::make_unique<Window> (*studio);
        perf::startStep ("window");
        window->onFirstFrame = [this]
        {
            perf::startStep ("first frame");
            // once the messages queued until now are through, it is free to use
            juce::MessageManager::callAsync (
                [this]
                {
                    perf::startFinished();
                    crash::note ("Started in " + perf::startText());
                    if (quitWhenStarted) systemRequestedQuit();
                });
        };
        if (crashHow > 0)
        {
            // nothing slow started, so the test has nothing to wait for
            juce::Timer::callAfterDelay (300, [crashHow] { crash::crashOnPurpose (crashHow); });
            return;
        }
        auto folders = PluginLibrary::defaultFolders();
        folders.addArray (juce::StringArray::fromLines (s.getValue ("pluginFolders")));
        folders.removeEmptyStrings();
        studio->library.start (folders);
        perf::startStep ("plug-in list");
        if (studio->livePilotWanted()) studio->letLivePilotIn (true);
        if (const auto c = studio->library.crashedLastTime(); c.isNotEmpty())
            studio->toast (c + " closed Loopblade last time, so it is switched off. Allow it again in the Arsenal", true);
        juce::Timer::callAfterDelay (500,
                                     [this]
                                     {
                                         if (! window) return;
                                         window->main().offerRecovery();
                                         if (! window->main().hasOverlay() && ! studio->settings.getBoolValue ("toured")) window->main().startTour();
                                     });
        openFrom (line);
    }
    void anotherInstanceStarted (const juce::String& line) override
    {
        if (window) window->toFront (true);
        openFrom (line);
    }
    void systemRequestedQuit() override
    {
        if (! window)
        {
            quit();
            return;
        }
        window->main().tryQuit (
            [this]
            {
                juce::Desktop::getInstance().setKioskModeComponent (nullptr);
                studio->settings.setValue ("window", window->getWindowStateAsString());
                studio->recovery.closeCleanly();
                quit();
            });
    }
    void shutdown() override
    {
        juce::Desktop::getInstance().setKioskModeComponent (nullptr);
        if (studio) studio->closeAllEditors();
        window.reset();
        studio.reset();
        RemoteInstance::waitForAll (2500);
    }

private:
    void openFrom (const juce::String& line)
    {
        const auto path = line.unquoted().trim();
        if (! window || ! juce::File::isAbsolutePath (path)) return;
        const juce::File f (path);
        if ((f.hasFileExtension ("loopblade") || f.hasFileExtension ("loopbladepack")) && f.existsAsFile()) window->main().openAny (f);
    }
    std::unique_ptr<Studio> studio;
    std::unique_ptr<Window> window;
    bool quitWhenStarted = false;
};
}
}

START_JUCE_APPLICATION (lb::App)
