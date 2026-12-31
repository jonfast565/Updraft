// +--------------------------------------------------------------------------------------------------+
// | File:        StoredValues.h                                                                      |
// | Description: Values the agent keeps as text in its state database (settings, pending records),   |
// |              read the way every agent version wrote them: a version that is rolled back reads    |
// |              what the newer one wrote, and the reverse.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/machine_care/Export.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::agent
{

// Values the agent keeps as text in its state database (settings, pending records), read the way every agent version
// wrote them: a version that is rolled back reads what the newer one wrote, and the reverse.
class UPDRAFT_MACHINE_CARE_EXPORT StoredValues
{
public:
    // What earlier agents wrote with Qt::ISODate: "YYYY-MM-DDTHH:MM[:SS[.fff]]" followed by Z, +HH:MM, +HHMM, +HH,
    // or nothing for a local time (base::LocalTime: the machine's zone, DST edges as Qt resolved them). Also ',' for
    // the fraction and a space for the T. Anything else (date only, 24:00, surrounding spaces) is nullopt.
    static std::optional<base::TimePoint> time(std::string_view text);

    static std::string timeText(base::TimePoint t)
    {
        return base::Time::toIso(t);
    } // UTC with Z: every version reads it

    // A local time with no offset, as Qt::ISODate wrote one ("2026-12-19T12:00:00"): for records the agent's windows
    // show as they are (pending releases), whose times must read as this machine's clock.
    static std::string localTimeText(base::TimePoint t);
    static base::TimePoint addLocalYears(base::TimePoint t, int years); // as QDateTime::addYears on a local time
    // The last command serial. "" (never set) is 0; anything that is not a whole number is nullopt, and the caller must
    // then refuse commands: a serial it cannot read must never let an old command replay.
    static std::optional<std::int64_t> serial(std::string_view text);

private:
    static std::optional<std::chrono::minutes> offset(std::string_view zone, bool* local);
    // Reads ":SS[.fff]" from *at on and moves *at behind it; true as well when there is none.
    static bool readSeconds(std::string_view text, std::size_t* at, int* second, int* ms);
};

} // namespace updraft::agent
