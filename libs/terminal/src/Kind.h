// +--------------------------------------------------------------------------------------------------+
// | File:        Kind.h                                                                              |
// | Description: The byte that says which terminal message follows.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>

namespace updraft::terminal
{

enum Kind : std::uint8_t
{
    kReady = 1,
    kResize,
    kInput,
    kPing,
    kWelcome,
    kOutput,
    kPong,
    kExit,
    kAck,
    kBye
};

} // namespace updraft::terminal
