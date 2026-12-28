// +--------------------------------------------------------------------------------------------------+
// | File:        Checked.h                                                                           |
// | Description: 64-bit integer arithmetic that reports overflow instead of wrapping (false =        |
// |              overflow; *out is then untouched).                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <limits>

namespace updraft::base
{

// 64-bit integer arithmetic that reports overflow instead of wrapping (false = overflow; *out is then untouched).
class Checked
{
public:
    using I = std::int64_t;
    static constexpr I kMax = std::numeric_limits<I>::max();
    static constexpr I kMin = std::numeric_limits<I>::min();

    static constexpr bool add(I a, I b, I* out)
    {
        if ((b > 0 && a > kMax - b) || (b < 0 && a < kMin - b))
        {
            return false;
        }

        *out = a + b;

        return true;
    }

    static constexpr bool sub(I a, I b, I* out)
    {
        if ((b < 0 && a > kMax + b) || (b > 0 && a < kMin + b))
        {
            return false;
        }

        *out = a - b;

        return true;
    }

    static constexpr bool mul(I a, I b, I* out)
    {
        if (a == 0 || b == 0)
        {
            *out = 0;

            return true;
        }

        if (a > 0 ? (b > 0 ? a > kMax / b : b < kMin / a) : (b > 0 ? a < kMin / b : a < kMax / b))
        {
            return false;
        }

        *out = a * b;

        return true;
    }
};

} // namespace updraft::base
