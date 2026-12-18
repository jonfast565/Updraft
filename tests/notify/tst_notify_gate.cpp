// notify::Gate without Qt types: an in-memory preference store and plain time points.
#include "updraft/notify/Gate.h"

#include <QtTest>

#include <map>

using namespace updraft::notify;
using namespace std::chrono;

namespace {
class MemoryPrefs : public Preferences {
public:
    bool value(const std::string &key, bool fallback) const override
    {
        const auto it = values.find(key);
        return it == values.end() ? fallback : it->second;
    }
    void setValue(const std::string &key, bool on) override { values[key] = on; }
    std::map<std::string, bool> values;
};
const updraft::base::TimePoint kT0 = *updraft::base::Time::parseIso("2026-12-18T10:00:00Z");
}

class TstNotifyGate : public QObject {
    Q_OBJECT
private slots:
    void decidesLikeTheQtNotifier()
    {
        MemoryPrefs prefs;
        Gate g(prefs);
        g.addCategory({"a", "A", "", true});
        g.addCategory({"b", "B", "", false});
        QVERIFY(g.enabled("a") && !g.enabled("b") && !g.enabled("unknown"));
        QCOMPARE(g.admit({"b", "", "t", "", Severity::Info, ""}, kT0).size(), size_t(0));
        QCOMPARE(g.admit({"a", "k", "t", "", Severity::Info, ""}, kT0).size(), size_t(1));
        QCOMPARE(g.admit({"a", "k", "t", "", Severity::Info, ""}, kT0 + minutes(9)).size(), size_t(0));   // same key
        QCOMPARE(g.admit({"a", "k", "t", "", Severity::Info, ""}, kT0 + minutes(10)).size(), size_t(1));
        g.setMuted(true);
        QVERIFY(prefs.values.at("notifications/muted"));
        QCOMPARE(g.admit({"a", "x", "t", "", Severity::Info, ""}, kT0 + minutes(20)).size(), size_t(0));
    }
    void overflowSummaryComesFirst()
    {
        MemoryPrefs prefs;
        Gate g(prefs);
        g.addCategory({"a", "A", "", true});
        for (int i = 0; i < Gate::kMaxPerMinute; ++i) QCOMPARE(g.admit({"a", std::to_string(i), "t", "", Severity::Info, ""}, kT0 + seconds(i)).size(), size_t(1));
        QVERIFY(g.admit({"a", "x", "t", "", Severity::Info, "page:x"}, kT0 + seconds(10)).empty());
        const auto out = g.admit({"a", "y", "t", "", Severity::Info, ""}, kT0 + seconds(70));
        QCOMPARE(out.size(), size_t(2));
        QCOMPARE(out[0].title, std::string("1 more notifications"));
        QCOMPARE(out[0].action, std::string("page:x"));
    }
    void text()
    {
        QCOMPARE(Gate::groupedTitle(3, "one", "%1 machines"), std::string("3 machines"));
        QCOMPARE(Gate::nameList({"a", "b", "c", "d"}), std::string("a, b, c and 1 more"));
    }
};

QTEST_APPLESS_MAIN(TstNotifyGate)
#include "tst_notify_gate.moc"
