#include "Zone.h"

#include "updraft/base/LocalDateTime.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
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

        if (!name.empty())
        {
            try
            {
                return locate_zone(name);
            }
            catch (const std::exception&)
            {
                // not a zone name: Windows' own zone
            }
        }

        return current_zone();
    }
    catch (const std::exception&)
    {
        return nullptr;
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
