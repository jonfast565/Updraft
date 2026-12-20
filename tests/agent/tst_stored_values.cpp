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



    // A record the Qt agent wrote reads whole (a member this version does not know survives), and what this version
    // writes reads back the same in Qt.
    void pendingRecordsRoundTrip()
    {
        const QJsonObject old{{"version", "2.0.0"}, {"from", "1.0.0"}, {"since", "2026-12-19T12:00:00"}, {"mode", "ask"}, {"reason", "approval"},
                              {"approved", true}, {"when", "window"}, {"installAt", "2026-12-20T02:00:00"}, {"future", QJsonObject{{"x", 1}}},
                              {"external", QJsonObject{{"sha256", "ab"}, {"size", 1234567.0}, {"url", "https://h/x.pkg"}}}};
        const QByteArray stored = QJsonDocument(old).toJson(QJsonDocument::Compact);
        agent::PendingRelease p = agent::PendingRelease::parse(stored.toStdString());
        UPDRAFT_COMPARE(p.version(), std::string("2.0.0"));
        REQUIRE(p.flag("approved"));
        UPDRAFT_COMPARE(p.time("installAt").value().time_since_epoch().count(), QDateTime::fromString("2026-12-20T02:00:00", Qt::ISODate).toMSecsSinceEpoch());
        UPDRAFT_COMPARE(p.member("external")["size"].asNumber(), 1234567.0);
        UPDRAFT_COMPARE(QJsonDocument::fromJson(QByteArray::fromStdString(p.stored())).object(), old);
        p.setTime("launchedAt", base::Time::now()).erase("when");
        const QJsonObject back = QJsonDocument::fromJson(QByteArray::fromStdString(p.stored())).object();
        REQUIRE((back.contains("future") && !back.contains("when")));
        UPDRAFT_COMPARE(QDateTime::fromString(back.value("launchedAt").toString(), Qt::ISODate).timeSpec(), Qt::LocalTime);
        for (const char *s : {"", "[]", "\"x\"", "not json", "{\"a\":"}) REQUIRE_MESSAGE(agent::PendingRelease::parse(s).empty(), s);
        UPDRAFT_COMPARE(agent::PendingRelease().stored(), std::string());   // an empty record clears the setting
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
UPDRAFT_CASE(TstStoredValues, pendingRecordsRoundTrip)
UPDRAFT_CASE(TstStoredValues, serials)
