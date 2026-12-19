// io::Metered: the platforms' answers mapped as Qt maps them, and (macOS) this machine's own path.
#include "updraft/io/Metered.h"

#include <QtTest>

using updraft::io::Metered;
using State = Metered::State;

class TstMetered : public QObject {
    Q_OBJECT
private slots:
    void applePaths()
    {
        QCOMPARE(Metered::fromApplePath(false, false), State::NotMetered);
        QCOMPARE(Metered::fromApplePath(true, false), State::Metered);    // cellular, a phone's hotspot
        QCOMPARE(Metered::fromApplePath(false, true), State::Metered);    // Low Data Mode
    }

    void windowsCosts()
    {
        QCOMPARE(Metered::fromWindowsCost(0x0), State::Unknown);
        QCOMPARE(Metered::fromWindowsCost(0x1), State::NotMetered);        // unrestricted
        QCOMPARE(Metered::fromWindowsCost(0x2), State::Metered);           // fixed
        QCOMPARE(Metered::fromWindowsCost(0x4 | 0x10000), State::Metered); // variable, roaming
        QCOMPARE(Metered::fromWindowsCost(0x1 | 0x20000), State::NotMetered);   // over the limit flag alone is no cost type
    }

    void networkManagerValues()
    {
        QCOMPARE(Metered::fromNetworkManager(0), State::Unknown);
        QCOMPARE(Metered::fromNetworkManager(1), State::Metered);
        QCOMPARE(Metered::fromNetworkManager(2), State::NotMetered);
        QCOMPARE(Metered::fromNetworkManager(3), State::Metered);
        QCOMPARE(Metered::fromNetworkManager(4), State::NotMetered);
        QCOMPARE(Metered::fromNetworkManager(9), State::Unknown);
    }

    void thisMachineAnswers()
    {
        QElapsedTimer t;
        t.start();
        const State first = Metered::state();
#ifdef __APPLE__
        QVERIFY(first != State::Unknown);   // the path monitor always reports a path, satisfied or not
#endif
        QCOMPARE(Metered::now(), first == State::Metered);
        QVERIFY2(t.elapsed() < 3000, qPrintable(QString::number(t.elapsed())));
        t.restart();
        Metered::state();
        QVERIFY(t.elapsed() < 100);   // later reads are the monitor's cached answer
    }
};

QTEST_GUILESS_MAIN(TstMetered)
#include "tst_metered.moc"
