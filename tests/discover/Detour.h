// +--------------------------------------------------------------------------------------------------+
// | File:        Detour.h                                                                            |
// | Description: Takes its entry out of the program's table again, whatever the test came to.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Detours.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstring>

using namespace updraft;

// Takes its entry out of the program's table again, whatever the test came to.
struct Detour
{
    std::string from;

    Detour(std::string origin, const io::Detours::Way& way)
        : from(std::move(origin))
    {
        REQUIRE(io::Detours::set(from, way));
    }

    ~Detour() { io::Detours::clear(from); }
};
