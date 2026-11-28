#include "App/Secrets.h"

namespace lb::secrets
{
bool has (const juce::String& name)
{
    return read (name).isNotEmpty();
}
}
