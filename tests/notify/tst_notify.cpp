// Notifier: muting, categories, de-duplication, the rate cap and grouping, against a recording sink.
#include "updraft/ui_style/Notifier.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace updraft::notify;

namespace {
class RecordingSink : public NotificationSink {
public:
    void show(const Notification &n) override { shown << n; }
    QList<Notification> shown;
};

const QDateTime kT0(QDate(2026, 12, 18), QTime(12, 0), QTimeZone::UTC);
Notification note(const QString &cat, const QString &key, const QString &title = "t") { return {cat, key, title, "body", Severity::Info, "page:x"}; }
}

class TstNotify : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    std::unique_ptr<QSettings> m_settings;
    RecordingSink m_sink;
    std::unique_ptr<Notifier> m_n;

private slots:
    void init()
    {
        m_sink.shown.clear();
        m_settings = std::make_unique<QSettings>(m_dir.filePath(QStringLiteral("s-%1.ini").arg(QTest::currentTestFunction())), QSettings::IniFormat);
        m_n = std::make_unique<Notifier>(&m_sink, m_settings.get());
        m_n->addCategory({"a", "A", "", true});
        m_n->addCategory({"b", "B", "", false});
    }

    void categoriesFollowTheirDefaultAndCanBeSwitched()
    {
        QVERIFY(m_n->notify(note("a", "1"), kT0));
        QVERIFY(!m_n->notify(note("b", "1"), kT0));              // off by default
        QVERIFY(!m_n->notify(note("nope", "1"), kT0));           // unregistered categories never speak
        m_n->setEnabled("b", true);
        QVERIFY(m_n->notify(note("b", "1"), kT0));
        m_n->setEnabled("a", false);
        QVERIFY(!m_n->notify(note("a", "2"), kT0));
        QCOMPARE(m_sink.shown.size(), 2);
    }

    void muteSilencesEverythingAndIsRemembered()
    {
        m_n->setMuted(true);
        QVERIFY(!m_n->notify(note("a", "1"), kT0));
        Notifier again(&m_sink, m_settings.get());
        again.addCategory({"a", "A", "", true});
        QVERIFY(again.muted());                                   // persisted in the settings
        again.setMuted(false);
        QVERIFY(again.notify(note("a", "1"), kT0));
    }

    void theSameKeyIsHeldBackForTenMinutes()
    {
        QVERIFY(m_n->notify(note("a", "k"), kT0));
        QVERIFY(!m_n->notify(note("a", "k"), kT0.addSecs(9 * 60)));
        QVERIFY(m_n->notify(note("a", "other"), kT0.addSecs(9 * 60)));
        QVERIFY(m_n->notify(note("a", "k"), kT0.addSecs(10 * 60)));
        QVERIFY(m_n->notify(note("a", {}, "no key: the title is the identity"), kT0.addSecs(11 * 60)));
        QVERIFY(!m_n->notify(note("a", {}, "no key: the title is the identity"), kT0.addSecs(12 * 60)));
    }

    void aFloodCollapsesIntoOneSummary()
    {
        for (int i = 0; i < Notifier::kMaxPerMinute; ++i) QVERIFY(m_n->notify(note("a", QString::number(i)), kT0.addSecs(i)));
        QVERIFY(!m_n->notify(note("a", "x"), kT0.addSecs(10)));
        QVERIFY(!m_n->notify(note("a", "y"), kT0.addSecs(11)));
        QCOMPARE(m_sink.shown.size(), Notifier::kMaxPerMinute);
        QVERIFY(m_n->notify(note("a", "later"), kT0.addSecs(90)));   // the minute has passed: the summary, then this one
        QCOMPARE(m_sink.shown.size(), Notifier::kMaxPerMinute + 2);
        QCOMPARE(m_sink.shown[Notifier::kMaxPerMinute].title, QString("2 more notifications"));
        QCOMPARE(m_sink.shown.last().key, QString("later"));
    }

    void clicksComeBackWithTheirAction()
    {
        QSignalSpy spy(m_n.get(), &Notifier::clicked);
        emit m_sink.clicked("page:machines");
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.first().first().toString(), QString("page:machines"));
    }

    void groupingText()
    {
        QCOMPARE(Notifier::groupedTitle(1, "Mac went offline", "%1 machines went offline"), QString("Mac went offline"));
        QCOMPARE(Notifier::groupedTitle(12, "Mac went offline", "%1 machines went offline"), QString("12 machines went offline"));
        QCOMPARE(Notifier::nameList({"a", "b"}), QString("a, b"));
        QCOMPARE(Notifier::nameList({"a", "b", "c", "d", "e"}), QString("a, b, c and 2 more"));
    }
};

QTEST_MAIN(TstNotify)
#include "tst_notify.moc"
