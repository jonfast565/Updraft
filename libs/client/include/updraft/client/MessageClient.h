// +--------------------------------------------------------------------------------------------------+
// | File:        MessageClient.h                                                                     |
// | Description: The tray app's side of the agent's message socket (agent::MessageEndpoint).         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/client/Export.h"
#include "updraft/client/ReceivedMessage.h"
#include "updraft/fleet/UserMessage.h"
#include "updraft/io/Reactor.h"
#include "updraft/io/Timer.h"
#include "updraft/ipc/AsyncClient.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::client
{

// The tray app's side of the agent's message socket (agent::MessageEndpoint). An agent whose owner has messages off has
// none: then this only looks again now and then. Everything runs on the reactor's thread.
class UPDRAFT_CLIENT_EXPORT MessageClient
{
public:
    using Changed = std::function<void(const std::vector<ReceivedMessage>& waiting)>;
    MessageClient(io::Reactor& reactor, const std::string& agentName);
    MessageClient(const MessageClient&) = delete;
    MessageClient& operator=(const MessageClient&) = delete;

    void onChanged(Changed f) { m_changed = std::move(f); } // only what the agent says: not when it goes away

    void setEvery(std::chrono::milliseconds every) { m_every = every; }

    void start();
    void shown(const std::string& id);

private:
    void tick();

    void got(const base::Json& list)
    {
        if (m_changed)
        {
            m_changed(ReceivedMessage::read(list));
        }
    }

    std::string m_name;
    io::Reactor& m_reactor;
    std::unique_ptr<ipc::AsyncClient> m_ipc;
    io::Timer m_timer;
    std::chrono::milliseconds m_every{ 15000 };
    Changed m_changed;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::client
