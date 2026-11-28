#include "Host/ClapWindow.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <windows.h>

namespace lb
{
struct ClapWindow::Impl
{
    juce::HWNDComponent holder;
    HWND parent = nullptr;
};

const char* ClapWindow::api()
{
    return "win32";
}

ClapWindow::ClapWindow (int w, int h) : impl (std::make_unique<Impl>())
{
    impl->parent = CreateWindowExW (0, L"STATIC", L"", WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, w, h, nullptr, nullptr, GetModuleHandleW (nullptr), nullptr);
}

ClapWindow::~ClapWindow()
{
    impl->holder.setHWND (nullptr);
    if (impl->parent != nullptr) DestroyWindow (impl->parent);
}

juce::Component& ClapWindow::holder()
{
    return impl->holder;
}

void ClapWindow::attach()
{
    impl->holder.setHWND (impl->parent);
}

void* ClapWindow::handle() const
{
    return impl->parent;
}
}
