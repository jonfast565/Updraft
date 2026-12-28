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
    void decidesLikeTheQtNotifier()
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

UPDRAFT_CASE(TstNotifyGate, decidesLikeTheQtNotifier)
