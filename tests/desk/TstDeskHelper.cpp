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
        Whole whole;

        whole.live();
        UPDRAFT_COMPARE(whole.rig.seenKey, whole.rig.machine.publicKey);
        whole.rig.v->send(InputEvent::key(0x04, true));
        UPDRAFT_TRY(!whole.rig.desktop.injected().empty(), 5000);
        whole.rig.desktop.setSession(SessionState::Active); // that signed somebody in
        test::Wait::wait(400);
        whole.rig.v.reset(); // the line drops
        UPDRAFT_TRY_MESSAGE(!whole.result.first.empty(), whole.history, 20000);
        UPDRAFT_COMPARE(whole.locks, 1);
        UPDRAFT_TRY(whole.left == 1, 5000);
        REQUIRE((whole.rig.desktop.holdsNothing() && !whole.rig.desktop.capturing()));
        REQUIRE(whole.history.find("key press") != std::string::npos);
    }

    // The tray app's End, over its own connection.
    void whoeverIsThereCanEndIt()
    {
        Whole whole;

        whole.rig.desktop.setSession(SessionState::Active);

        client::DeskClient app(test::TestLoop::loop(), whole.name());
        Json sharing;
        client::DeskClient::Listener listener;

        listener.sharing = [&](const Json& s)
        {
            sharing = s;
        };

        app.setListener(std::move(listener));
        app.start();
        whole.live();
        UPDRAFT_TRY(sharing["live"].asBool(false), 5000);
        REQUIRE(sharing["who"].asString().find("Alex") ==
                std::string::npos); // by the name the agent verified, which this rig has none of
        UPDRAFT_COMPARE(sharing["code"].asString(), whole.rig.code);
        app.endShared();
        UPDRAFT_TRY(whole.result == std::make_pair(std::string("applied"), std::string("ended-here")), 5000);
        UPDRAFT_COMPARE(whole.locks, 0);
        UPDRAFT_TRY(whole.left == 1, 5000);
        UPDRAFT_TRY(!sharing.isObject(), 5000);
    }

    // An agent that isn't the system can't say that nobody need be asked.
    void worksForTheSystemOnly()
    {
        Whole whole;
        whole.system = false;

        whole.ask();
        UPDRAFT_TRY(whole.left == 1, 10000);
        UPDRAFT_COMPARE(whole.result.first, std::string("refused"));
        REQUIRE(!whole.rig.desktop.isOpen());
    }

    void goesWithTheAgent()
    {
        Whole whole;

        whole.live();
        whole.socket.reset();
        UPDRAFT_TRY(whole.left == 1, 5000);
        REQUIRE(!whole.rig.desktop.capturing());
    }
};

UPDRAFT_CASE(TstDeskHelper, signsInAndLeavesItLocked)
UPDRAFT_CASE(TstDeskHelper, whoeverIsThereCanEndIt)
UPDRAFT_CASE(TstDeskHelper, worksForTheSystemOnly)
UPDRAFT_CASE(TstDeskHelper, goesWithTheAgent)
