#include "Wanted.h"

#include "updraft/desk/TestDesktop.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>

using namespace updraft;
using namespace updraft::desk;

Wanted Wanted::read(int argc, char** argv)
{
    using S = TestDesktop::Scene;

    static const std::map<std::string, S> scenes
    {
        {
            "pattern",
            S::Pattern
        },
        {
            "still",
            S::Still
        },
        {
            "typing",
            S::Typing
        },
        {
            "scrolling",
            S::Scrolling
        },
        {
            "windows",
            S::Windows
        }
    };

    Wanted w;

    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        const std::string key = a.substr(0, a.find('='));
        const std::string value = a.find('=') == std::string::npos ? "" : a.substr(a.find('=') + 1);
        if (a == "h264")
        {
            w.h264 = true;
        }
        else if (a == "tiles")
        {
            w.h264 = false;
        }
        else if (a == "lighter")
        {
            w.lighter = true;
        }
        else if (a == "pointer")
        {
            w.pointer = true;
        }
        else if (key == "seconds")
        {
            w.seconds = std::atoi(value.c_str());
        }
        else if (key == "fps")
        {
            w.fps = std::atoi(value.c_str());
        }
        else if (key == "mbit")
        {
            w.mbit = std::atof(value.c_str());
        }
        else if (key == "wait")
        {
            w.wait = std::atof(value.c_str());
        }
        else if (key == "size")
        {
            std::sscanf(value.c_str(), "%dx%d", &w.width, &w.height);
        }
        else if (key == "scene" && scenes.contains(value))
        {
            w.scene = scenes.at(value), w.name = value;
        }
        else
        {
            std::fprintf(stderr, "what is \"%s\"?\n", a.c_str());
            std::exit(2);
        }
    }

    return w;
}
