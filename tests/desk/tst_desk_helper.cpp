// The agent's helper for a screen nobody sits at, against the agent's own broker and socket and a real relay: from the signed command to the lock.
#include "DeskRig.h"
#include "RootText.h"
#include "updraft/agent/DeskBroker.h"
#include "updraft/agent/DeskEndpoint.h"
#include "updraft/base/AppPaths.h"
#include "updraft/client/DeskClient.h"
#include "updraft/desk_helper/DeskHelper.h"
#include "updraft/fleet/CommandBuilder.h"

#include "Files.h"
#include "Joined.h"
#include "Operators.h"
#include "Test.h"
#include "TestLoop.h"
#include "TestUtil.h"

using namespace desktest;
using agent::DeskBroker;
using base::Json;

namespace
{

class Borrowed final : public Desktop
{
public:
    explicit Borrowed(TestDesktop& d)
        : m_d(d)
    {}

    std::string backend() const override { return m_d.backend(); }

    Permissions permissions() override { return m_d.permissions(); }

    SessionState sessionState() override { return m_d.sessionState(); }

    bool open(desk::Scope s, std::string* err) override { return m_d.open(s, err); }

    void close() override { m_d.close(); }

    std::vector<Display> displays() override { return m_d.displays(); }

    bool startCapture(int d, int fps, FrameSink s, std::string* err) override
    {
        return m_d.startCapture(d, fps, std::move(s), err);
    }

    void stopCapture() override { m_d.stopCapture(); }

    bool inject(const InputEvent& e, std::string* err) override { return m_d.inject(e, err); }

    void releaseAll() override { m_d.releaseAll(); }

    void onEnded(EndedFn f) override { m_d.onEnded(std::move(f)); }

private:
    TestDesktop& m_d;
};

struct Whole
{
    Rig rig; // the console's side, the relay and the made-up screen
    test::TempDir dir;
    test::Operator alex
    {
        "Alex from IT",
        { "desktop" }
    };
    std::unique_ptr<agent::MachineIdentity> me;
    std::unique_ptr<DeskBroker> broker;
    std::unique_ptr<agent::DeskEndpoint> socket;
    std::unique_ptr<desk_helper::DeskHelper> helper;
    std::pair<std::string, std::string> result;
    std::string history;
    fleet::Command command;
    int locks = 0, left = 0;
    bool system = true;

    Whole()
    {
        me = test::Joined::in(dir.path(), rig.machineId, rig.machine);
        rig.desktop.setSession(SessionState::NoUser);
        REQUIRE(rig.startRelay());
        DeskBroker::Options o;
        o.config = { true, true, false, true, 60, 60, true };
        o.reportUrl = "http://127.0.0.1";
        o.machineId = rig.machineId;
        o.identity = me.get();
        o.ticket = [](const std::string& session)
        {
            return fleet::RelayTicket::agent("report", session);
        };

        DeskBroker::Host h;
        h.result = [this](const std::string&, const std::string& outcome, const std::string& code)
        {
            result = { outcome, code };
        };

        h.chunk = [](const std::string&, const agent::ScriptChunk&) {};
        h.log = [this](const std::string&, const std::string& m)
        {
            history += m + "\n";
        };

        h.changed = [this]
        {
            if (socket)
            {
                socket->announce();
            }
        };

        h.trust = [this](const fleet::ApprovedBy&)
        {
            return *Json::parse(test::Operators::fleet({ &alex }).json());
        };

        h.openHelper = [this](const std::string& pass)
        {
            return start(pass);
        };

        h.lockScreen = [this]
        {
            ++locks;
        };

        broker = std::make_unique<DeskBroker>(test::TestLoop::loop(), std::move(o), std::move(h));
        socket = std::make_unique<agent::DeskEndpoint>(test::TestLoop::loop(), *broker, base::AppPaths::Scope::User);
        std::string why;
        REQUIRE_MESSAGE(socket->listen(name(), &why), why);
    }

    std::string name() const { return dir.filePath("a"); }

    std::string start(const std::string& pass)
    {
        desk_helper::DeskHelper::Options o;
        o.agent = name();
        o.pass = pass;
        o.every = std::chrono::milliseconds(100);
        o.desktop = [this]
        {
            return std::make_unique<Borrowed>(rig.desktop);
        };

        o.systemCheck = [this](const std::string&, const ipc::Peer&)
        {
            return system;
        };

        helper = std::make_unique<desk_helper::DeskHelper>(test::TestLoop::loop(), std::move(o),
                                                           [this]
                                                           {
                                                               ++left;
                                                           });
        helper->start();
        return {};
    }

    void ask()
    {
        fleet::DesktopGrant g;
        g.session = rig.session;
        g.scope = desk::Scope::Control;
        g.minutes = 20;
        g.viewerKey = rig.viewer.keys.publicKey;
        g.relay = rig.url();
        const auto built = fleet::CommandBuilder::buildDesktop(g, rig.machineId, base::Time::now(), 0, 15);
        REQUIRE_MESSAGE(built.command, built.error);
        command = *built.command;
        command.account = alex.id();
        UPDRAFT_COMPARE(broker->start(command, test::Operators::sign(command, alex)), std::string());
    }

    void live()
    {
        ask();
        rig.startViewer();
        UPDRAFT_TRY_MESSAGE(rig.waitFor(
                                [&]
                                {
                                    return rig.pictures > 1;
                                },
                                1),
                            (history + rig.said()), 15000);
    }
};

} // namespace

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
