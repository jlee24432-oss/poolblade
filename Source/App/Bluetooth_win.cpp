#include "App/Bluetooth.h"
// Windows' GUID in full first: C++/WinRT only names it, which Clang does not accept
#include <unknwn.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <atomic>
#include <deque>
#include <set>
#include <thread>

#pragma comment(lib, "windowsapp.lib")

namespace lb
{
namespace wf = winrt::Windows::Foundation;
namespace bt = winrt::Windows::Devices::Bluetooth;
namespace de = winrt::Windows::Devices::Enumeration;

struct BluetoothPairing::Impl
{
    mutable juce::CriticalSection lock;
    Status status;
    std::atomic<bool> stop { false }, busy { false };

    struct Found
    {
        winrt::hstring id;
        bool lowEnergy;
    };
    std::deque<Found> queue;
    std::set<juce::String> seen;

    void set (State s, const juce::String& text)
    {
        const juce::ScopedLock sl (lock);
        status = { s, text };
    }
    bool waitFor (int ms) const
    {
        for (int t = 0; t < ms && ! stop; t += 50) juce::Thread::sleep (50);
        return ! stop;
    }

    void run()
    {
        winrt::init_apartment (winrt::apartment_type::multi_threaded);
        try
        {
            search();
        }
        catch (const winrt::hresult_error& e)
        {
            set (State::failed, "Windows reported: " + juce::String (e.message().c_str()));
        }
        catch (...)
        {
            set (State::failed, "Bluetooth could not be used.");
        }
        winrt::uninit_apartment();
        busy = false;
    }

    static bool radioIsOn()
    {
        const auto adapter = bt::BluetoothAdapter::GetDefaultAsync().get();
        if (! adapter) return false;
        const auto radio = adapter.GetRadioAsync().get();
        return radio && radio.State() == winrt::Windows::Devices::Radios::RadioState::On;
    }

    // a controller Windows knows but that is switched off needs waking, not pairing
    static juce::String pairedButAsleep()
    {
        for (const auto& d : de::DeviceInformation::FindAllAsync (bt::BluetoothLEDevice::GetDeviceSelectorFromPairingState (true)).get())
            if (const auto dev = bt::BluetoothLEDevice::FromIdAsync (d.Id()).get();
                dev && isController (juce::String (dev.Name().c_str()), 0, dev.Appearance().RawValue()) && dev.ConnectionStatus() == bt::BluetoothConnectionStatus::Disconnected)
                return juce::String (dev.Name().c_str());
        for (const auto& d : de::DeviceInformation::FindAllAsync (bt::BluetoothDevice::GetDeviceSelectorFromPairingState (true)).get())
            if (const auto dev = bt::BluetoothDevice::FromIdAsync (d.Id()).get();
                dev && isController (juce::String (dev.Name().c_str()), dev.ClassOfDevice().RawValue(), 0) && dev.ConnectionStatus() == bt::BluetoothConnectionStatus::Disconnected)
                return juce::String (dev.Name().c_str());
        return {};
    }

    void search()
    {
        if (! radioIsOn())
        {
            set (State::noRadio, "Bluetooth is off, or this computer has none. Turn it on in Windows, then try again.");
            return;
        }
        const auto asleep = pairedButAsleep();
        set (State::searching, asleep.isNotEmpty()
                                   ? asleep + " is already paired: press its guide button to wake it. To pair a new one, hold its pairing button until the light flashes."
                                   : juce::String ("Searching. Hold the pairing button on your controller until its light flashes quickly."));
        auto watch = [this] (const winrt::hstring& selector, bool lowEnergy)
        {
            auto w = de::DeviceInformation::CreateWatcher (selector, nullptr, de::DeviceInformationKind::AssociationEndpoint);
            w.Added (
                [this, lowEnergy] (const de::DeviceWatcher&, const de::DeviceInformation& d)
                {
                    const juce::ScopedLock sl (lock);
                    if (seen.insert (juce::String (d.Id().c_str())).second) queue.push_back ({ d.Id(), lowEnergy });
                });
            w.Updated ([] (const de::DeviceWatcher&, const de::DeviceInformationUpdate&) {});
            w.Start();
            return w;
        };
        const auto classic = watch (bt::BluetoothDevice::GetDeviceSelectorFromPairingState (false), false);
        const auto low = watch (bt::BluetoothLEDevice::GetDeviceSelectorFromPairingState (false), true);
        bool done = false;
        const auto until = juce::Time::getMillisecondCounter() + 60000u;
        while (! stop && ! done && juce::Time::getMillisecondCounter() < until)
        {
            Found f;
            bool have = false;
            {
                const juce::ScopedLock sl (lock);
                if (! queue.empty())
                {
                    f = queue.front();
                    queue.pop_front();
                    have = true;
                }
            }
            if (! have)
            {
                waitFor (200);
                continue;
            }
            try
            {
                done = consider (f);
            }
            catch (const winrt::hresult_error&)
            {
                // it went out of range while being asked about
            }
        }
        for (auto& w : { classic, low })
            if (w.Status() == de::DeviceWatcherStatus::Started || w.Status() == de::DeviceWatcherStatus::EnumerationCompleted) w.Stop();
        waitFor (200);
        if (stop)
            set (State::idle, {});
        else if (! done)
        {
            const juce::ScopedLock sl (lock);
            if (status.state == State::searching)
                status = { State::nothingFound, "No controller answered. Hold its pairing button until the light flashes quickly, then press Bluetooth again. Xbox 360 pads and "
                                                "the first Xbox One pads have no Bluetooth: use their USB cable or wireless receiver." };
        }
    }

    bool consider (const Found& f)
    {
        juce::String name;
        juce::uint32 cod = 0;
        int appearance = 0;
        de::DeviceInformation info { nullptr };
        if (f.lowEnergy)
        {
            const auto d = bt::BluetoothLEDevice::FromIdAsync (f.id).get();
            if (! d) return false;
            name = juce::String (d.Name().c_str());
            appearance = d.Appearance().RawValue();
            info = d.DeviceInformation();
        }
        else
        {
            const auto d = bt::BluetoothDevice::FromIdAsync (f.id).get();
            if (! d) return false;
            name = juce::String (d.Name().c_str());
            cod = d.ClassOfDevice().RawValue();
            info = d.DeviceInformation();
        }
        if (! isController (name, cod, appearance) || ! info.Pairing().CanPair()) return false;
        set (State::pairing, "Found " + name + ". Pairing...");
        const auto custom = info.Pairing().Custom();
        // only the kind that needs no code: a controller has no keys or screen to check one with
        const auto token = custom.PairingRequested (
            [] (const de::DeviceInformationCustomPairing&, const de::DevicePairingRequestedEventArgs& a)
            {
                if (a.PairingKind() == de::DevicePairingKinds::ConfirmOnly) a.Accept();
            });
        const auto r = custom.PairAsync (de::DevicePairingKinds::ConfirmOnly, de::DevicePairingProtectionLevel::Default).get();
        custom.PairingRequested (token);
        if (r.Status() == de::DevicePairingResultStatus::Paired || r.Status() == de::DevicePairingResultStatus::AlreadyPaired)
        {
            set (State::paired, name + " is paired and ready. You can put the mouse down.");
            return true;
        }
        set (State::failed, name + " did not finish pairing. Hold its pairing button again, then press Bluetooth.");
        return true;
    }
};

BluetoothPairing::BluetoothPairing() : impl (std::make_shared<Impl>()) {}

BluetoothPairing::~BluetoothPairing()
{
    impl->stop = true;      // the thread keeps its own share of impl and ends by itself
}

void BluetoothPairing::start()
{
    if (impl->busy) return;
    impl->stop = false;
    impl->busy = true;
    {
        const juce::ScopedLock sl (impl->lock);
        impl->seen.clear();
        impl->queue.clear();
        impl->status = { State::searching, "Starting Bluetooth..." };
    }
    std::thread ([i = impl] { i->run(); }).detach();
}

void BluetoothPairing::cancel()
{
    impl->stop = true;
}
bool BluetoothPairing::isBusy() const
{
    return impl->busy;
}

BluetoothPairing::Status BluetoothPairing::status() const
{
    const juce::ScopedLock sl (impl->lock);
    return impl->status;
}

void BluetoothPairing::openWindowsSettings()
{
    juce::URL ("ms-settings:bluetooth").launchInDefaultBrowser();
}
}
