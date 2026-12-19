// Stored settings read the same in every agent version: times written by the Qt agent (local times without an offset,
// UTC with Z) parse as QDateTime parsed them, what the std writer emits parses back in Qt, and a command serial that
// cannot be read never reads as 0.
#include "updraft/agent/StoredValues.h"

#include <QDateTime>
#include <QTimeZone>
#include <QtTest>

using namespace updraft;
using agent::StoredValues;

namespace {
qint64 msOf(const base::TimePoint &t) { return t.time_since_epoch().count(); }
} // namespace

class TstStoredValues : public QObject {
    Q_OBJECT
private slots:
    void timesParseAsQtParsedThem_data()
    {
        QTest::addColumn<QString>("text");
        // what the Qt agent wrote (m_now() is local: no offset) and what it would accept
        for (const char *s : {"2026-12-19T12:00:00", "2026-07-04T08:30:15", "2026-03-08T02:30:00", "2026-11-01T01:30:00",
                              "2026-12-19T12:00", "2026-12-19T12:00:00.5", "2026-12-19T12:00:00.123", "2026-12-19T12:00:00Z",
                              "2026-12-19T12:00:00z", "2026-12-19T12:00:00+01:00", "2026-12-19T12:00:00-05:30", "2026-12-19T12:00:00+0100",
                              "2026-12-19T12:00:00+01", "2026-12-19 12:00:00", "2026-12-19T12:00:00,5Z", "2026-12-19T12:00:00.1234Z",
                              "2000-02-29T23:59:59Z", "1999-12-31T23:59:59"})
            QTest::newRow(s) << QString::fromLatin1(s);
    }
    void timesParseAsQtParsedThem()
    {
        QFETCH(QString, text);
        const QDateTime qt = QDateTime::fromString(text, Qt::ISODate);
        QVERIFY(qt.isValid());
        const auto ours = StoredValues::time(text.toStdString());
        QVERIFY(ours);
        QCOMPARE(msOf(*ours), qt.toMSecsSinceEpoch());
    }

    // Stricter than Qt on purpose: the agent never wrote these
    void oddTimesAreRefused()
    {
        for (const char *s : {"", "2026-12-19", "2026-12-19T24:00:00", " 2026-12-19T12:00:00Z", "2026-02-30T00:00:00Z", "2026-12-19T12:00:00+25:00",
                              "2026-12-19T12:00:00Q", "2026-12-19T12:00:00.Z", "garbage"})
            QVERIFY2(!StoredValues::time(s), s);
    }

    // What the std code writes, every version reads; a local time the Qt agent wrote survives a round trip.
    void writtenTimesReadInQt()
    {
        const base::TimePoint t = base::Time::now();
        const base::TimePoint secs = std::chrono::floor<std::chrono::seconds>(t);
        const QDateTime back = QDateTime::fromString(QString::fromStdString(StoredValues::timeText(t)), Qt::ISODate);
        QCOMPARE(back.toMSecsSinceEpoch(), msOf(secs));
        const QString localText = QDateTime::currentDateTime().toString(Qt::ISODate);
        const auto parsed = StoredValues::time(localText.toStdString());
        QVERIFY(parsed);
        QCOMPARE(QDateTime::fromString(QString::fromStdString(StoredValues::timeText(*parsed)), Qt::ISODate),
                 QDateTime::fromString(localText, Qt::ISODate));
    }

    void serials()
    {
        QCOMPARE(StoredValues::serial(""), std::optional<std::int64_t>(0));
        QCOMPARE(StoredValues::serial("42"), std::optional<std::int64_t>(42));
        QCOMPARE(StoredValues::serial("9007199254740993"), std::optional<std::int64_t>(9007199254740993LL));
        for (const char *s : {"x", "12x", " 12", "-1", "1.5", "99999999999999999999"}) QVERIFY2(!StoredValues::serial(s), s);
    }
};

QTEST_GUILESS_MAIN(TstStoredValues)
#include "tst_stored_values.moc"
