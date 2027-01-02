// +--------------------------------------------------------------------------------------------------+
// | File:        SteadyTime.h                                                                        |
// | Description: A clock that nobody sets, on every Mac OS X.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <mach/mach_time.h>

namespace updraft::macosx
{

// A clock that nobody sets, on every Mac OS X.
struct SteadyTime
{
    static std::uint64_t milliseconds()
    {
        static const mach_timebase_info_data_t base = []
        {
            mach_timebase_info_data_t out = { 1, 1 };

            mach_timebase_info(&out);
            return out;
        }();

        return std::uint64_t(double(mach_absolute_time()) * base.numer / base.denom / 1e6);
    }
};

} // namespace updraft::macosx
