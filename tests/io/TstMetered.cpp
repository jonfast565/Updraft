// io::Metered: the platforms' answers mapped as Qt maps them, and (macOS) this machine's own path.
#include "support/ElapsedTimer.h"
#include "support/Test.h"
#include "updraft/io/Metered.h"

using updraft::io::Metered;
using State = Metered::State;

class TstMetered
{
public:
    void applePaths()
    {
        UPDRAFT_COMPARE(Metered::fromApplePath(false, false), State::NotMetered);
        UPDRAFT_COMPARE(Metered::fromApplePath(true, false), State::Metered); // cellular, a phone's hotspot
        UPDRAFT_COMPARE(Metered::fromApplePath(false, true), State::Metered); // Low Data Mode
    }

    void windowsCosts()
    {
        UPDRAFT_COMPARE(Metered::fromWindowsCost(0x0), State::Unknown);
        UPDRAFT_COMPARE(Metered::fromWindowsCost(0x1), State::NotMetered);        // unrestricted
        UPDRAFT_COMPARE(Metered::fromWindowsCost(0x2), State::Metered);           // fixed
        UPDRAFT_COMPARE(Metered::fromWindowsCost(0x4 | 0x10000), State::Metered); // variable, roaming
        UPDRAFT_COMPARE(Metered::fromWindowsCost(0x1 | 0x20000),
                        State::NotMetered); // over the limit flag alone is no cost type
    }

    void networkManagerValues()
    {
        UPDRAFT_COMPARE(Metered::fromNetworkManager(0), State::Unknown);
        UPDRAFT_COMPARE(Metered::fromNetworkManager(1), State::Metered);
        UPDRAFT_COMPARE(Metered::fromNetworkManager(2), State::NotMetered);
        UPDRAFT_COMPARE(Metered::fromNetworkManager(3), State::Metered);
        UPDRAFT_COMPARE(Metered::fromNetworkManager(4), State::NotMetered);
        UPDRAFT_COMPARE(Metered::fromNetworkManager(9), State::Unknown);
    }

    void thisMachineAnswers()
    {
        ::updraft::test::ElapsedTimer t;

        t.start();

        const State first = Metered::state();

#ifdef __APPLE__
        REQUIRE(first != State::Unknown); // the path monitor always reports a path, satisfied or not
#endif
        UPDRAFT_COMPARE(Metered::now(), first == State::Metered);
        REQUIRE_MESSAGE(t.elapsed() < 3000, (std::to_string(t.elapsed())).c_str());
        t.restart();
        Metered::state();
        REQUIRE(t.elapsed() < 100); // later reads are the monitor's cached answer
    }
};

UPDRAFT_CASE(TstMetered, applePaths)
UPDRAFT_CASE(TstMetered, windowsCosts)
UPDRAFT_CASE(TstMetered, networkManagerValues)
UPDRAFT_CASE(TstMetered, thisMachineAnswers)
