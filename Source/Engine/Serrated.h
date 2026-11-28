// Serrated Blade's engine, and what the blade needs to draw its tables.
#pragma once
#include "Engine/Device.h"

namespace lb
{
DevicePtr makeSerrated();
// one built-in table: a sample of its cycle, for pictures
float tableSample (int table, float position, float phase, int level = 0);      // level: 0 brightest .. 9 a sine
}
