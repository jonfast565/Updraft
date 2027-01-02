// +--------------------------------------------------------------------------------------------------+
// | File:        Beside.h                                                                            |
// | Description: A helper beside the test, in a thread instead of a program.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Pipe.h"
#include "PretendScreen.h"
#include "updraft/legacy/FarScreen.h"

#include <cstring>
#include <thread>

using namespace updraft;

// A helper beside the test, in a thread instead of a program.
struct Beside
{
    test::PretendScreen real{ 200, 130, legacy::Screen::Layout::Xrgb32 };
    std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(legacy::FarScreen::kMemory);
    std::shared_ptr<Pipe> pipe;
    std::thread helper;
    int started = 0;
    int stopped = 0;
    bool nobody = false;
    std::uint64_t now = 100000;
    legacy::FarScreen far
    {
        {
            [this]
            {
                return start();
            },
            [this]
            {
                stop();
            },
            [this]
            {
                return now;
            },
            [](int) {}
        }
    };

    std::optional<legacy::FarScreen::Helper> start();

    void stop()
    {
        ++stopped;
        helper.join();
    }
};
