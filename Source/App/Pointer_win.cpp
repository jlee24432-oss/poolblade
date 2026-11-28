#include "App/Pointer.h"
#include <windows.h>

namespace lb::pointer
{
namespace
{
void send (DWORD flags, int dx = 0, int dy = 0, int data = 0)
{
    INPUT i {};
    i.type = INPUT_MOUSE;
    i.mi.dwFlags = flags;
    i.mi.dx = dx;
    i.mi.dy = dy;
    i.mi.mouseData = (DWORD) data;
    SendInput (1, &i, sizeof (i));
}
}

void move (int dx, int dy)
{
    send (MOUSEEVENTF_MOVE, dx, dy);
}

void wheel (int amount)
{
    send (MOUSEEVENTF_WHEEL, 0, 0, amount);
}

void button (bool right, bool down)
{
    send (right ? (down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP) : (down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP));
}
}
