// Windows' own machine learning, on the graphics card when it can.
#include "Host/StemNet.h"
#include <cmath>
// Windows' GUID in full first: C++/WinRT only names it, which Clang does not accept
#include <unknwn.h>
#pragma warning(push, 0)
#include <winrt/Windows.AI.MachineLearning.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#pragma warning(pop)
#pragma comment(lib, "windowsapp.lib")

namespace lb
{
namespace ml = winrt::Windows::AI::MachineLearning;

namespace
{
[[noreturn]] void say (const winrt::hresult_error& e)
{
    throw StemNetError { "Windows could not run the network: " + juce::String (e.message().c_str()) };
}
}

struct StemNet::Impl
{
    void open (ml::LearningModelDeviceKind kind)
    {
        ml::LearningModelSessionOptions options;
        options.BatchSizeOverride (1);
        session = ml::LearningModelSession (model, ml::LearningModelDevice (kind), options);
    }
    void run (const std::vector<float>& in, std::vector<float>& out)
    {
        ml::LearningModelBinding binding (session);
        binding.Bind (inputName, ml::TensorFloat::CreateFromArray (shape, winrt::array_view<const float> (in)));
        const auto result = session.Evaluate (binding, L"");
        const auto tensor = result.Outputs().Lookup (outputName).as<ml::TensorFloat>();
        out.resize (expected);
        if (tensor.GetAsVectorView().GetMany (0, winrt::array_view<float> (out)) != out.size())
            throw winrt::hresult_error (winrt::hresult (static_cast<int32_t> (0x80004005)), L"The network gave back too little");
    }
    ml::LearningModel model { nullptr };
    ml::LearningModelSession session { nullptr };
    winrt::hstring inputName, outputName;
    std::vector<int64_t> shape;
    size_t expected = 0;
};

StemNet::StemNet (const juce::File& file, bool gpu, std::vector<int64_t> inputShape, size_t answer) : impl (std::make_unique<Impl>())
{
    try
    {
        auto& i = *impl;
        i.shape = std::move (inputShape);
        i.expected = answer;
        size_t given = 1;
        for (auto v : i.shape) given *= (size_t) v;
        i.model = ml::LearningModel::LoadFromFilePath (winrt::hstring (file.getFullPathName().toWideCharPointer()));
        for (const auto& f : i.model.InputFeatures()) i.inputName = f.Name();
        for (const auto& f : i.model.OutputFeatures()) i.outputName = f.Name();
        if (gpu) try
            {
                i.open (ml::LearningModelDeviceKind::DirectXHighPerformance);
                std::vector<float> in (given), out;
                // something quiet rather than nothing: some drivers only refuse, or go wrong, when asked to work
                for (size_t k = 0; k < in.size(); ++k) in[k] = 0.01f * (float) ((k * 7919) % 97) / 97;
                i.run (in, out);
                onGpu = out.size() == i.expected && std::isfinite (out[1000]) && std::isfinite (out[i.expected / 2]);
            }
            catch (const winrt::hresult_error&)
            {
                onGpu = false;
            }
        if (! onGpu) i.open (ml::LearningModelDeviceKind::Cpu);
    }
    catch (const winrt::hresult_error& e)
    {
        say (e);
    }
}

StemNet::~StemNet() = default;

void StemNet::run (const std::vector<float>& in, std::vector<float>& out)
{
    try
    {
        impl->run (in, out);
    }
    catch (const winrt::hresult_error& e)
    {
        say (e);
    }
}

StemNetThread::StemNetThread()
{
    try
    {
        winrt::init_apartment (winrt::apartment_type::multi_threaded);
        mine = true;
    }
    catch (const winrt::hresult_error&)
    {
        // this thread already has one, of the other kind: that works too
    }
}

StemNetThread::~StemNetThread()
{
    if (mine) winrt::uninit_apartment();
}
}
