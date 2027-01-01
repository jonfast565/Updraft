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

    Wanted wanted;

    for (int i = 1; i < argc; ++i)
    {
        const std::string one = argv[i];
        const std::string key = one.substr(0, one.find('='));
        const std::string value = one.find('=') == std::string::npos ? "" : one.substr(one.find('=') + 1);
        if (one == "h264")
        {
            wanted.h264 = true;
        }
        else if (one == "tiles")
        {
            wanted.h264 = false;
        }
        else if (one == "lighter")
        {
            wanted.lighter = true;
        }
        else if (one == "pointer")
        {
            wanted.pointer = true;
        }
        else if (one == "sound")
        {
            wanted.sound = true;
        }
        else if (key == "seconds")
        {
            wanted.seconds = std::atoi(value.c_str());
        }
        else if (key == "fps")
        {
            wanted.fps = std::atoi(value.c_str());
        }
        else if (key == "mbit")
        {
            wanted.mbit = std::atof(value.c_str());
        }
        else if (key == "wait")
        {
            wanted.wait = std::atof(value.c_str());
        }
        else if (key == "size")
        {
            std::sscanf(value.c_str(), "%dx%d", &wanted.width, &wanted.height);
        }
        else if (key == "scene" && scenes.contains(value))
        {
            wanted.scene = scenes.at(value), wanted.name = value;
        }
        else
        {
            std::fprintf(stderr, "what is \"%s\"?\n", one.c_str());
            std::exit(2);
        }
    }

    return wanted;
}
