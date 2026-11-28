// App/Pointer.h with no system behind it: a controller's pointer mode does nothing.
#include "App/Pointer.h"

namespace lb::pointer
{
void move (int, int) {}
void wheel (int) {}
void button (bool, bool) {}
}
