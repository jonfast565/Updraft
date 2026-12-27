// +--------------------------------------------------------------------------------------------------+
// | File:        Leftover.h                                                                          |
// | Description: A side whose session ended and that has not asked for the last messages yet.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "HttpSide.h"
#include "Side.h"

#include <cstdlib>

namespace updraft::desk_relay
{

// A side whose session ended and that has not asked for the last messages yet.
struct Leftover
{
    std::string session;
    std::shared_ptr<HttpSide> side;
    Clock::time_point until{};
};

} // namespace updraft::desk_relay
