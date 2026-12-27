#include "support/RootText.h"
#include "support/Test.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "updraft/client/DeskClient.h"
#include "Whole.h"

using namespace updraft;
using namespace updraft::desk;
using base::Json;

class TstDeskHelper
{
public:
    void signsInAndLeavesItLocked()
    {
        Whole w;
        w.live();
        UPDRAFT_COMPARE(w.rig.seenKey, w.rig.machine.publicKey);
        w.rig.v->send(InputEvent::key(0x04, true));
        UPDRAFT_TRY(!w.rig.desktop.injected().empty(), 5000);
        w.rig.desktop.setSession(SessionState::Active); // that signed somebody in
        test::Wait::wait(400);
        w.rig.v.reset(); // the line drops
        UPDRAFT_TRY_MESSAGE(!w.result.first.empty(), w.history, 20000);
        UPDRAFT_COMPARE(w.locks, 1);
        UPDRAFT_TRY(w.left == 1, 5000);
        REQUIRE((w.rig.desktop.holdsNothing() && !w.rig.desktop.capturing()));
        REQUIRE(w.history.find("key press") != std::string::npos);
    }

    // The tray app's End, over its own connection.
    void whoeverIsThereCanEndIt()
    {
        Whole w;
        w.rig.desktop.setSession(SessionState::Active);
        client::DeskClient app(test::TestLoop::loop(), w.name());
        Json sharing;
        client::DeskClient::Listener l;
        l.sharing = [&](const Json& s)
        {
            sharing = s;
        };

        app.setListener(std::move(l));
        app.start();
        w.live();
        UPDRAFT_TRY(sharing["live"].asBool(false), 5000);
        REQUIRE(sharing["who"].asString().find("Alex") ==
                std::string::npos); // by the name the agent verified, which this rig has none of
        UPDRAFT_COMPARE(sharing["code"].asString(), w.rig.code);
        app.endShared();
        UPDRAFT_TRY(w.result == std::make_pair(std::string("applied"), std::string("ended-here")), 5000);
        UPDRAFT_COMPARE(w.locks, 0);
        UPDRAFT_TRY(w.left == 1, 5000);
        UPDRAFT_TRY(!sharing.isObject(), 5000);
    }

    // An agent that isn't the system can't say that nobody need be asked.
    void worksForTheSystemOnly()
    {
        Whole w;
        w.system = false;
        w.ask();
        UPDRAFT_TRY(w.left == 1, 10000);
        UPDRAFT_COMPARE(w.result.first, std::string("refused"));
        REQUIRE(!w.rig.desktop.isOpen());
    }

    void goesWithTheAgent()
    {
        Whole w;
        w.live();
        w.socket.reset();
        UPDRAFT_TRY(w.left == 1, 5000);
        REQUIRE(!w.rig.desktop.capturing());
    }
};

UPDRAFT_CASE(TstDeskHelper, signsInAndLeavesItLocked)
UPDRAFT_CASE(TstDeskHelper, whoeverIsThereCanEndIt)
UPDRAFT_CASE(TstDeskHelper, worksForTheSystemOnly)
UPDRAFT_CASE(TstDeskHelper, goesWithTheAgent)
