#include "Seen.h"

#include <cstring>
#include <X11/Xlib.h>
#include <cstdio>
#include <sys/wait.h>
#include <chrono>
#include <thread>
#include <utility>

std::pair<int, int> Seen::pointer() const
{
    std::this_thread::sleep_for(std::chrono::milliseconds(80));

    ::Window a, b;
    int x = 0;
    int y = 0;
    int c;
    int e;
    unsigned m;

    XQueryPointer(d, DefaultRootWindow(d), &a, &b, &x, &y, &c, &e, &m);
    return { x, y };
}

bool Seen::anyKey() const
{
    std::this_thread::sleep_for(std::chrono::milliseconds(80));

    char keys[32];

    XQueryKeymap(d, keys);

    for (const char k : keys)
    {
        if (k)
        {
            return true;
        }
    }

    return false;
}
