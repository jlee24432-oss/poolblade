// Moving and pressing the real mouse pointer, for a controller's pointer mode. The system's own: Pointer_win.cpp.
#pragma once

namespace lb::pointer
{
void move (int dx, int dy);              // from where it is, in the screen's own pixels
void wheel (int amount);                 // 120 is one notch away from the user
void button (bool right, bool down);
}
