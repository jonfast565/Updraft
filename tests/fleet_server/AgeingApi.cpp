#include "AgeingApi.h"

#include "updraft/base/Time.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace updraft;

void AgeingApi::lastSeenDaysAgo(const std::string& machine, int days) const
{
    std::string err;
    const auto db = db::Database::open("sqlite://" + dir.filePath("fleet.sqlite"), &err);

    REQUIRE_MESSAGE(db, err.c_str());

    for (const char* table : { "machine_telemetry", "machine_state", "reports" })
    {
        REQUIRE(db->execute(std::string("UPDATE ") + table + " SET received = ? WHERE machine = ?",
                            { base::Time::toIso(base::Time::now() - std::chrono::days(days)), machine }));
    }
}
