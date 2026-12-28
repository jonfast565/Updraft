#include "Zone.h"

#include "updraft/base/LocalDateTime.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <string>

namespace updraft::base
{

using namespace std::chrono;
#ifdef UPDRAFT_ZONE_DATABASE
const time_zone* Zone::get()
{
    try
    {
        char* tz = nullptr;
        std::size_t n = 0;
        const bool named = _dupenv_s(&tz, &n, "TZ") == 0 && tz && *tz;
        const std::string name = named ? tz : "";

        std::free(tz);

        const time_zone* chosen = called(name);

        return chosen ? chosen : current_zone();
    }
    catch (const std::exception&)
    {
        return nullptr;
    }
}

const time_zone* Zone::called(const std::string& name)
{
    if (name.empty())
    {
        return nullptr;
    }

    try
    {
        return locate_zone(name);
    }
    catch (const std::exception&)
    {
        return nullptr; // not a zone name: Windows' own zone
    }
}

LocalDateTime Zone::from(local_seconds t)
{
    const local_days localDays = floor<days>(t);
    const year_month_day ymd{ localDays };
    const hh_mm_ss hms{ t - localDays };
    return
    {
        int(ymd.year()), int(unsigned(ymd.month())), int(unsigned(ymd.day())), int(hms.hours().count()),
        int(hms.minutes().count()), int(hms.seconds().count())
    };
}

#endif

} // namespace updraft::base
