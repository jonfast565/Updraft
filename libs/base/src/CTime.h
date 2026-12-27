// +--------------------------------------------------------------------------------------------------+
// | File:        CTime.h                                                                             |
// | Description: Thin, testable wrappers over the C library calls.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/LocalDateTime.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <optional>

#if defined(_WIN32) && !defined(UPDRAFT_WIN9X)
#define UPDRAFT_ZONE_DATABASE
#endif
namespace updraft::base
{

using namespace std::chrono;

// Thin, testable wrappers over the C library calls.
class CTime
{
public:
    static std::tm toTm(const LocalDateTime& l, int isDst);

    static LocalDateTime fromTm(const std::tm& tm)
    {
        return { tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec };
    }

    static std::tm local(std::time_t t);

    // mktime with a DST guess; nullopt when the result does not show the same wall time (the guess was wrong).
    static std::optional<std::time_t> exact(const LocalDateTime& l, int isDst);
};

} // namespace updraft::base
