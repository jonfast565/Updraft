// +--------------------------------------------------------------------------------------------------+
// | File:        DeskHelper.h                                                                        |
// | Description: One session on a machine nobody sits at.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/client/DeskClient.h"
#include "updraft/client/DeskOffer.h"
#include "updraft/desk/HostSession.h"
#include "updraft/desk_helper/Export.h"
#include "updraft/io/Reactor.h"
#include "updraft/io/Timer.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace updraft::desk_helper
{

// One session on a machine nobody sits at. The agent starts this for it (agent::SessionHelper) with a pass good for
// that session alone. It has no window and asks nobody: what it may do is the owner's `desktop.unattended`, a command a
// person signed, and an agent that runs as the system, each checked here once more. It ends with its session, with the
// agent, and when no offer comes.
class UPDRAFT_DESK_HELPER_EXPORT DeskHelper
{
public:
    struct Options
    {
        std::string agent; // the agent's socket name
        std::string pass;
        std::function<std::unique_ptr<desk::Desktop>()> desktop;               // empty: desk::Backends::unattended
        std::function<ipc::Peer(std::intptr_t)> serverLookup;                  // tests: who serves the agent's socket
        std::function<bool(const std::string&, const ipc::Peer&)> systemCheck; // tests
        std::chrono::milliseconds every{ 1000 };
        std::chrono::milliseconds offerWithin{ 40000 };
    };

    // `over`: nothing is left to do; on the reactor's thread, once.
    DeskHelper(io::Reactor& reactor, Options options, std::function<void()> over);
    ~DeskHelper();
    DeskHelper(const DeskHelper&) = delete;
    DeskHelper& operator=(const DeskHelper&) = delete;

    void start();
    void stop(); // lets go of the mouse and keyboard, and tells the agent

private:
    base::Json status() const;
    void onOffer(const base::Json& offer);
    void begin(const base::Json& offer);
    void runSession();
    void ended(const desk::HostSession::Summary& s);
    void leave();
    void later(std::function<void()> f); // any thread

    io::Reactor& m_reactor;
    Options m_opt;
    std::function<void()> m_over;
    std::unique_ptr<desk::Desktop> m_desktop;
    client::DeskClient m_client;
    io::Timer m_wait;
    std::optional<client::DeskOffer> m_offer;
    client::DeskClient::Doing m_doing;
    std::unique_ptr<desk::HostSession> m_session;
    bool m_left = false;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::desk_helper
