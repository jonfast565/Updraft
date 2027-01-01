// +--------------------------------------------------------------------------------------------------+
// | File:        Wanted.h                                                                            |
// | Description: The command line options of the remote desktop benchmark: scene, size, frame rate,  |
// |              codec and duration.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/TestDesktop.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace updraft;
using namespace updraft::desk;

struct Wanted
{
    bool h264 = false;
    bool lighter = false;
    bool pointer = false;
    bool sound = false;
    int seconds = 10;
    int fps = 60;
    int width = 1920;
    int height = 1080;
    double mbit = 0;
    double wait = 0;
    TestDesktop::Scene scene = TestDesktop::Scene::Pattern;
    std::string name = "pattern";

    static Wanted read(int argc, char** argv);
};
