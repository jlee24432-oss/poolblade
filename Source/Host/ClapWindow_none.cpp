// Host/ClapWindow.h with no system behind it: there is no window to give a CLAP plug-in, so its own editor is not shown.
#include "Host/ClapWindow.h"

namespace lb
{
struct ClapWindow::Impl
{
    juce::Component nothing;
};

const char* ClapWindow::api() { return "none"; }
ClapWindow::ClapWindow (int, int) : impl (std::make_unique<Impl>()) {}
ClapWindow::~ClapWindow() = default;
juce::Component& ClapWindow::holder() { return impl->nothing; }
void ClapWindow::attach() {}
void* ClapWindow::handle() const { return nullptr; }
}
