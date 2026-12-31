// notify::Gate without Qt types: an in-memory preference store and plain time points.
#include "MemoryPrefs.h"
#include "support/Test.h"
#include "updraft/notify/Gate.h"
#include "updraft/notify/Severity.h"

using namespace updraft::notify;
using namespace std::chrono;

namespace
{

const updraft::base::TimePoint kT0 = *updraft::base::Time::parseIso("2026-12-18T10:00:00Z");

}

class TstNotifyGate
{
public:
    void overflowSummaryComesFirst()
    {
        MemoryPrefs prefs;
        Gate gate(prefs);

        gate.addCategory({ "a", "A", "", true });

        for (int i = 0; i < Gate::kMaxPerMinute; ++i)
        {
            UPDRAFT_COMPARE(
                gate.admit({ "a", std::to_string(i), "t", "", Severity::Info, "" }, kT0 + seconds(i)).size(),
                size_t(1));
        }

        REQUIRE(gate.admit({ "a", "x", "t", "", Severity::Info, "page:x" }, kT0 + seconds(10)).empty());

        const auto out = gate.admit({ "a", "y", "t", "", Severity::Info, "" }, kT0 + seconds(70));

        UPDRAFT_COMPARE(out.size(), size_t(2));
        UPDRAFT_COMPARE(out[0].title, std::string("1 more notifications"));
        UPDRAFT_COMPARE(out[0].action, std::string("page:x"));
    }

    void text()
    {
        UPDRAFT_COMPARE(Gate::groupedTitle(3, "one", "%1 machines"), std::string("3 machines"));
        UPDRAFT_COMPARE(Gate::nameList({ "a", "b", "c", "d" }), std::string("a, b, c and 1 more"));
    }

    void switchesMuteAndRepeats()
    {
        MemoryPrefs prefs;
        Gate gate(prefs);

        gate.addCategory({ "a", "A", "", true });
        gate.addCategory({ "b", "B", "", false });
        REQUIRE((gate.enabled("a") && !gate.enabled("b") && !gate.enabled("unknown")));
        UPDRAFT_COMPARE(gate.admit({ "b", "", "t", "", Severity::Info, "" }, kT0).size(), size_t(0));
        UPDRAFT_COMPARE(gate.admit({ "a", "k", "t", "", Severity::Info, "" }, kT0).size(), size_t(1));
        UPDRAFT_COMPARE(gate.admit({ "a", "k", "t", "", Severity::Info, "" }, kT0 + minutes(9)).size(),
                        size_t(0)); // same key
        UPDRAFT_COMPARE(gate.admit({ "a", "k", "t", "", Severity::Info, "" }, kT0 + minutes(10)).size(), size_t(1));
        gate.setMuted(true);
        REQUIRE(prefs.values.at("notifications/muted"));
        UPDRAFT_COMPARE(gate.admit({ "a", "x", "t", "", Severity::Info, "" }, kT0 + minutes(20)).size(), size_t(0));
    }
};

UPDRAFT_CASE(TstNotifyGate, overflowSummaryComesFirst)
UPDRAFT_CASE(TstNotifyGate, text)
UPDRAFT_CASE(TstNotifyGate, switchesMuteAndRepeats)
