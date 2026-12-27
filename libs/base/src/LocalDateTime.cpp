#include "updraft/base/LocalDateTime.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace updraft::base
{

using namespace std::chrono;

int LocalDateTime::weekday() const
{
    const std::chrono::weekday wd
    {
        sys_days
        {
            year_month_day
            {
                std::chrono::year(year), std::chrono::month(unsigned(month)), std::chrono::day(unsigned(day))
            }
        }
    };

    return int(wd.iso_encoding());
}

} // namespace updraft::base
