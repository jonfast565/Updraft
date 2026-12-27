// +--------------------------------------------------------------------------------------------------+
// | File:        Kind.h                                                                              |
// | Description: The number that says which management message the bytes hold.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>

namespace updraft::manage
{

enum Kind : std::uint8_t
{
    kReady = 1,
    kPing,
    kList,
    kAct,
    kEnd,
    kReadLog,
    kStopLog,
    kAck,
    kWelcome,
    kServices,
    kProcesses,
    kSources,
    kLines,
    kDone,
    kPong,
    kBye,
    kProgress,
    kFinishLog
};

} // namespace updraft::manage
