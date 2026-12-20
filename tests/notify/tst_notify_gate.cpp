// notify::Gate without Qt types: an in-memory preference store and plain time points.
#include "updraft/notify/Gate.h"

#include "Test.h"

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

class TstNotifyGate {
public:
    void decidesLikeTheQtNotifier()
    {
        MemoryPrefs prefs;
        Gate g(prefs);
        g.addCategory({"a", "A", "", true});
        g.addCategory({"b", "B", "", false});
        REQUIRE((g.enabled("a") && !g.enabled("b") && !g.enabled("unknown")));
        UPDRAFT_COMPARE(g.admit({"b", "", "t", "", Severity::Info, ""}, kT0).size(), size_t(0));
        UPDRAFT_COMPARE(g.admit({"a", "k", "t", "", Severity::Info, ""}, kT0).size(), size_t(1));
        UPDRAFT_COMPARE(g.admit({"a", "k", "t", "", Severity::Info, ""}, kT0 + minutes(9)).size(), size_t(0));   // same key
        UPDRAFT_COMPARE(g.admit({"a", "k", "t", "", Severity::Info, ""}, kT0 + minutes(10)).size(), size_t(1));
        g.setMuted(true);
        REQUIRE(prefs.values.at("notifications/muted"));
        UPDRAFT_COMPARE(g.admit({"a", "x", "t", "", Severity::Info, ""}, kT0 + minutes(20)).size(), size_t(0));
    }
    void overflowSummaryComesFirst()
    {
        MemoryPrefs prefs;
        Gate g(prefs);
        g.addCategory({"a", "A", "", true});
        for (int i = 0; i < Gate::kMaxPerMinute; ++i) UPDRAFT_COMPARE(g.admit({"a", std::to_string(i), "t", "", Severity::Info, ""}, kT0 + seconds(i)).size(), size_t(1));
        REQUIRE(g.admit({"a", "x", "t", "", Severity::Info, "page:x"}, kT0 + seconds(10)).empty());
        const auto out = g.admit({"a", "y", "t", "", Severity::Info, ""}, kT0 + seconds(70));
        UPDRAFT_COMPARE(out.size(), size_t(2));
        UPDRAFT_COMPARE(out[0].title, std::string("1 more notifications"));
        UPDRAFT_COMPARE(out[0].action, std::string("page:x"));
    }
    void text()
    {
        UPDRAFT_COMPARE(Gate::groupedTitle(3, "one", "%1 machines"), std::string("3 machines"));
        UPDRAFT_COMPARE(Gate::nameList({"a", "b", "c", "d"}), std::string("a, b, c and 1 more"));
    }
};

UPDRAFT_CASE(TstNotifyGate, decidesLikeTheQtNotifier)
UPDRAFT_CASE(TstNotifyGate, overflowSummaryComesFirst)
UPDRAFT_CASE(TstNotifyGate, text)
