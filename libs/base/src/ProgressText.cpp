#include "updraft/base/ProgressText.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace updraft::base
{

std::string ProgressText::twoDigits(long long v)
{
    return (v < 10 ? "0" : "") + std::to_string(v);
}

std::string ProgressText::duration(double seconds)
{
    if (!std::isfinite(seconds) || seconds < 0)
    {
        return "--:--";
    }

    const long long result = std::llround(seconds);

    if (result < 3600)
    {
        return std::to_string(result / 60) + ":" + twoDigits(result % 60);
    }

    return std::to_string(result / 3600) + ":" + twoDigits((result % 3600) / 60) + ":" + twoDigits(result % 60);
}

std::string ProgressText::bar(double f, int width)
{
    f = std::isfinite(f) ? std::clamp(f, 0.0, 1.0) : 0.0;
    width = std::max(1, width);

    const int filled = int(std::floor(f * width));
    std::string pct = std::to_string(int(std::floor(f * 100)));

    pct.insert(0, pct.size() < 3 ? 3 - pct.size() : 0, ' ');
    return "[" + std::string(size_t(filled), '#') + std::string(size_t(width - filled), '.') + "] " + pct + "%";
}

} // namespace updraft::base
