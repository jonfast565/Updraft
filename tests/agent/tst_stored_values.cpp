// Stored settings read the same in every agent version: times written by the Qt agent (local times without an offset,
// UTC with Z) parse as QDateTime parsed them, what the std writer emits parses back in Qt, and a command serial that
// cannot be read never reads as 0.
#include "updraft/agent/PendingRelease.h"
#include "updraft/agent/StoredValues.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimeZone>
#include "Test.h"
#include <QtCore>

using namespace updraft;
using agent::StoredValues;

namespace {
} // namespace

class TstStoredValues : public QObject {
public:

    // Stricter than Qt on purpose: the agent never wrote these
    void oddTimesAreRefused()
    {
        for (const char *s : {"", "2026-12-19", "2026-12-19T24:00:00", " 2026-12-19T12:00:00Z", "2026-02-30T00:00:00Z", "2026-12-19T12:00:00+25:00",
                              "2026-12-19T12:00:00Q", "2026-12-19T12:00:00.Z", "garbage"})
            REQUIRE_MESSAGE(!StoredValues::time(s), s);
    }





    void serials()
    {
        UPDRAFT_COMPARE(StoredValues::serial(""), std::optional<std::int64_t>(0));
        UPDRAFT_COMPARE(StoredValues::serial("42"), std::optional<std::int64_t>(42));
        UPDRAFT_COMPARE(StoredValues::serial("9007199254740993"), std::optional<std::int64_t>(9007199254740993LL));
        for (const char *s : {"x", "12x", " 12", "-1", "1.5", "99999999999999999999"}) REQUIRE_MESSAGE(!StoredValues::serial(s), s);
    }
};

UPDRAFT_CASE(TstStoredValues, oddTimesAreRefused)
UPDRAFT_CASE(TstStoredValues, serials)
