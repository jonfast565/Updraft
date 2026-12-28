// Stored settings read the same in every agent version: times written by the Qt agent (local times without an offset,
// UTC with Z) parse as QDateTime parsed them, what the std writer emits parses back in Qt, and a command serial that
// cannot be read never reads as 0.
#include "support/Rows.h"
#include "support/Test.h"
#include "updraft/agent/PendingRelease.h"
#include "updraft/agent/StoredValues.h"
#include "updraft/base/LocalTime.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimeZone>
#include <QtCore>
#include <QByteArray>
#include <QDate>
#include <QObject>
#include <QString>
#include <QTime>

using namespace updraft;
using agent::StoredValues;

namespace
{

qint64 msOf(const base::TimePoint& t)
{
    return t.time_since_epoch().count();
}

}

class TstStoredValues : public QObject
{
public:
    void timesParseAsQtParsedThem_data()
    {
        ::updraft::test::Rows::column("text");

        // what the Qt agent wrote (m_now() is local: no offset) and what it would accept
        for (const char* s :
             {
                 "2026-12-19T12:00:00", "2026-07-04T08:30:15", "2026-03-08T02:30:00", "2026-11-01T01:30:00",
                 "2026-12-19T12:00", "2026-12-19T12:00:00.5", "2026-12-19T12:00:00.123", "2026-12-19T12:00:00Z",
                 "2026-12-19T12:00:00z", "2026-12-19T12:00:00+01:00", "2026-12-19T12:00:00-05:30",
                 "2026-12-19T12:00:00+0100", "2026-12-19T12:00:00+01", "2026-12-19 12:00:00", "2026-12-19T12:00:00,5Z",
                 "2026-12-19T12:00:00.1234Z", "2000-02-29T23:59:59Z", "1999-12-31T23:59:59"
             })
        {
            ::updraft::test::Rows::newRow(s) << static_cast<QString>(QString::fromLatin1(s));
        }
    }

    void timesParseAsQtParsedThem()
    {
        UPDRAFT_FETCH(QString, text);

        const QDateTime qt = QDateTime::fromString(text, Qt::ISODate);

        REQUIRE(qt.isValid());

        const auto ours = StoredValues::time(text.toStdString());

        REQUIRE(ours);
        UPDRAFT_COMPARE(msOf(*ours), qt.toMSecsSinceEpoch());
    }

    // What the std code writes, every version reads; a local time the Qt agent wrote survives a round trip.
    void writtenTimesReadInQt()
    {
        const base::TimePoint time = base::Time::now();
        const base::TimePoint secs = std::chrono::floor<std::chrono::seconds>(time);
        const QDateTime back = QDateTime::fromString(QString::fromStdString(StoredValues::timeText(time)), Qt::ISODate);

        UPDRAFT_COMPARE(back.toMSecsSinceEpoch(), msOf(secs));

        const QString localText = QDateTime::currentDateTime().toString(Qt::ISODate);
        const auto parsed = StoredValues::time(localText.toStdString());

        REQUIRE(parsed);
        UPDRAFT_COMPARE(QDateTime::fromString(QString::fromStdString(StoredValues::timeText(*parsed)), Qt::ISODate),
                        QDateTime::fromString(localText, Qt::ISODate));
    }

    // Pending releases are shown by the agent's windows as they are: their times stay local with no offset, exactly as
    // Qt wrote a local QDateTime, so the windows keep showing this machine's clock.
    void localTimesAreWrittenAsQtWroteThem()
    {
        for (const qint64 ms :
        {
            qint64(0), qint64(1782000000123), qint64(1772935200000), qint64(1793502000000),
            QDateTime::currentMSecsSinceEpoch()
        })
        {
            const QString qt = QDateTime::fromMSecsSinceEpoch(ms).toString(Qt::ISODate);
            const std::string ours = StoredValues::localTimeText(base::TimePoint(std::chrono::milliseconds(ms)));

            UPDRAFT_COMPARE(QString::fromStdString(ours), qt);

            const QDateTime back = QDateTime::fromString(QString::fromStdString(ours), Qt::ISODate);

            UPDRAFT_COMPARE(back.timeSpec(), Qt::LocalTime);
            UPDRAFT_COMPARE(back.toMSecsSinceEpoch(), ms / 1000 * 1000);
        }
    }

    // A record the Qt agent wrote reads whole (a member this version does not know survives), and what this version
    // writes reads back the same in Qt.
    void pendingRecordsRoundTrip()
    {
        const QJsonObject old
        {
            {
                "version",
                "2.0.0"
            },
            {
                "from",
                "1.0.0"
            },
            {
                "since",
                "2026-12-19T12:00:00"
            },
            {
                "mode",
                "ask"
            },
            {
                "reason",
                "approval"
            },
            {
                "approved",
                true
            },
            {
                "when",
                "window"
            },
            {
                "installAt",
                "2026-12-20T02:00:00"
            },
            {
                "future",
                QJsonObject{ { "x", 1 } }
            },
            {
                "external",
                QJsonObject{ { "sha256", "ab" }, { "size", 1234567.0 }, { "url", "https://h/x.pkg" } }
            }
        };

        const QByteArray stored = QJsonDocument(old).toJson(QJsonDocument::Compact);
        agent::PendingRelease release = agent::PendingRelease::parse(stored.toStdString());

        UPDRAFT_COMPARE(release.version(), std::string("2.0.0"));
        REQUIRE(release.flag("approved"));
        UPDRAFT_COMPARE(release.time("installAt").value().time_since_epoch().count(),
                        QDateTime::fromString("2026-12-20T02:00:00", Qt::ISODate).toMSecsSinceEpoch());
        UPDRAFT_COMPARE(release.member("external")["size"].asNumber(), 1234567.0);
        UPDRAFT_COMPARE(QJsonDocument::fromJson(QByteArray::fromStdString(release.stored())).object(), old);
        release.setTime("launchedAt", base::Time::now()).erase("when");

        const QJsonObject back = QJsonDocument::fromJson(QByteArray::fromStdString(release.stored())).object();

        REQUIRE((back.contains("future") && !back.contains("when")));
        UPDRAFT_COMPARE(QDateTime::fromString(back.value("launchedAt").toString(), Qt::ISODate).timeSpec(),
                        Qt::LocalTime);

        for (const char* s : { "", "[]", "\"x\"", "not json", "{\"a\":" })
        {
            REQUIRE_MESSAGE(agent::PendingRelease::parse(s).empty(), s);
        }

        UPDRAFT_COMPARE(agent::PendingRelease().stored(), std::string()); // an empty record clears the setting
    }

    // Log text and "a year from now" as the Qt engine computed them on a local QDateTime.
    void localHelpersMatchQt()
    {
        for (const QDateTime& d :
             {
                 QDateTime(QDate(2026, 12, 19), QTime(12, 34, 56)), QDateTime(QDate(2028, 2, 29), QTime(3, 0)),
                 QDateTime(QDate(2026, 3, 8), QTime(1, 59)), QDateTime(QDate(2026, 7, 1), QTime(23, 59, 59))
             })
        {
            const base::TimePoint time(std::chrono::milliseconds(d.toMSecsSinceEpoch()));

            UPDRAFT_COMPARE(QString::fromStdString(updraft::base::LocalTime::text(time)),
                            d.toString("yyyy-MM-dd HH:mm"));
            UPDRAFT_COMPARE(msOf(StoredValues::addLocalYears(time, 1)), d.addYears(1).toMSecsSinceEpoch());
        }
    }
};

UPDRAFT_DATA_CASE(TstStoredValues, timesParseAsQtParsedThem)
UPDRAFT_CASE(TstStoredValues, writtenTimesReadInQt)
UPDRAFT_CASE(TstStoredValues, localTimesAreWrittenAsQtWroteThem)
UPDRAFT_CASE(TstStoredValues, pendingRecordsRoundTrip)
UPDRAFT_CASE(TstStoredValues, localHelpersMatchQt)
