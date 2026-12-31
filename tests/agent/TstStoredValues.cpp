// Stored settings read the same in every agent version: times written by the Qt agent (local times without an offset,
// UTC with Z) parse as QDateTime parsed them, what the std writer emits parses back in Qt, and a command serial that
// cannot be read never reads as 0.
#include "support/Test.h"
#include "updraft/agent_install/PendingRelease.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/machine_care/StoredValues.h"

#include <chrono>
#include <map>
#include <string>

using namespace updraft;
using agent::StoredValues;

class TstStoredValues
{
public:
    // Stricter than Qt on purpose: the agent never wrote these
    void oddTimesAreRefused()
    {
        for (const char* s :
             {
                 "", "2026-12-19", "2026-12-19T24:00:00", " 2026-12-19T12:00:00Z", "2026-02-30T00:00:00Z",
                 "2026-12-19T12:00:00+25:00", "2026-12-19T12:00:00Q", "2026-12-19T12:00:00.Z", "garbage"
             })
        {
            REQUIRE_MESSAGE(!StoredValues::time(s), s);
        }
    }

    void serials()
    {
        UPDRAFT_COMPARE(StoredValues::serial(""), std::optional<std::int64_t>(0));
        UPDRAFT_COMPARE(StoredValues::serial("42"), std::optional<std::int64_t>(42));
        UPDRAFT_COMPARE(StoredValues::serial("9007199254740993"), std::optional<std::int64_t>(9007199254740993LL));

        for (const char* s : { "x", "12x", " 12", "-1", "1.5", "99999999999999999999" })
        {
            REQUIRE_MESSAGE(!StoredValues::serial(s), s);
        }
    }

    void timesWithAnOffset()
    {
        for (const auto& [text, want] :
             std::map<std::string, std::string>
             {
                 { "2026-12-19T12:00:00Z", "2026-12-19T12:00:00Z" },
                 { "2026-12-19T12:00:00z", "2026-12-19T12:00:00Z" },
                 { "2026-12-19T12:00:00+01:00", "2026-12-19T11:00:00Z" },
                 { "2026-12-19T12:00:00-05:30", "2026-12-19T17:30:00Z" },
                 { "2026-12-19T12:00:00+0100", "2026-12-19T11:00:00Z" },
                 { "2026-12-19 12:00:00+01", "2026-12-19T11:00:00Z" },
                 { "2026-12-19T12:00Z", "2026-12-19T12:00:00Z" },
                 { "2000-02-29T23:59:59Z", "2000-02-29T23:59:59Z" }
             })
        {
            const auto time = StoredValues::time(text);

            REQUIRE_MESSAGE(time, text);
            UPDRAFT_COMPARE(base::Time::toIso(*time), want);
        }

        for (const auto& [text, ms] : std::map<std::string, int>
        {
            { "2026-12-19T12:00:00.5Z", 500 },
            { "2026-12-19T12:00:00,25Z", 250 },
            { "2026-12-19T12:00:00.123Z", 123 },
            { "2026-12-19T12:00:00.1239Z", 123 }
        })
        {
            UPDRAFT_COMPARE((*StoredValues::time(text) - *StoredValues::time("2026-12-19T12:00:00Z")).count(), ms);
        }

        for (const char* bad :
             { "2026-12-19T12:00:00+1", "2026-12-19T12:00:00+01:60", "2026-12-19T12:0x", "2026-12-19T12:00:xx" })
        {
            REQUIRE_MESSAGE(!StoredValues::time(bad), bad);
        }
    }

    // The windows show them as they are: this machine's clock, no offset.
    void localTimes()
    {
        for (const char* text : { "2026-12-19T12:00:00", "2026-07-04T08:30:15", "1999-12-31T23:59:59" })
        {
            const auto time = StoredValues::time(text);

            REQUIRE_MESSAGE(time, text);
            UPDRAFT_COMPARE(StoredValues::localTimeText(*time), std::string(text));
            UPDRAFT_COMPARE(base::LocalTime::text(*time),
                            base::Text::replaceAll(std::string(text).substr(0, 16), "T", " "));
        }

        const auto now = base::Time::now();

        UPDRAFT_COMPARE(*StoredValues::time(StoredValues::timeText(now)),
                        std::chrono::floor<std::chrono::seconds>(now));
        UPDRAFT_COMPARE(
            StoredValues::localTimeText(StoredValues::addLocalYears(*StoredValues::time("2026-07-01T23:59:59"), 1)),
            std::string("2027-07-01T23:59:59"));
        UPDRAFT_COMPARE(
            StoredValues::localTimeText(StoredValues::addLocalYears(*StoredValues::time("2028-02-29T03:00:00"), 1)),
            std::string("2029-02-28T03:00:00")); // a year without that day
    }

    // A member this version does not know stays in the record.
    void aRecordOfAWaitingUpdate()
    {
        const std::string stored =
            R"({"approved":true,"external":{"sha256":"ab","size":1234567,"url":"https://h/x.pkg"},"from":"1.0.0","future":{"x":1},"installAt":"2026-12-20T02:00:00","mode":"ask","reason":"approval","since":"2026-12-19T12:00:00","version":"2.0.0","when":"window"})";
        agent::PendingRelease release = agent::PendingRelease::parse(stored);

        UPDRAFT_COMPARE(release.version(), std::string("2.0.0"));
        UPDRAFT_COMPARE(release.reason(), std::string("approval"));
        REQUIRE((release.flag("approved") && release.time("installAt") == StoredValues::time("2026-12-20T02:00:00")));
        UPDRAFT_COMPARE(release.member("external")["size"].asNumber(), 1234567.0);
        UPDRAFT_COMPARE(release.stored(), stored);
        release.setTime("launchedAt", *StoredValues::time("2026-12-20T02:00:01")).erase("when");
        REQUIRE((release.has("future") && !release.has("when")));
        UPDRAFT_COMPARE(release.text("launchedAt"), std::string("2026-12-20T02:00:01")); // local, without an offset

        for (const char* s : { "", "[]", "\"x\"", "not json", "{\"a\":" })
        {
            REQUIRE_MESSAGE(agent::PendingRelease::parse(s).empty(), s);
        }

        UPDRAFT_COMPARE(agent::PendingRelease().stored(), std::string()); // an empty record clears the setting
    }
};

UPDRAFT_CASE(TstStoredValues, oddTimesAreRefused)
UPDRAFT_CASE(TstStoredValues, serials)
UPDRAFT_CASE(TstStoredValues, timesWithAnOffset)
UPDRAFT_CASE(TstStoredValues, localTimes)
UPDRAFT_CASE(TstStoredValues, aRecordOfAWaitingUpdate)
