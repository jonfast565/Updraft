// +--------------------------------------------------------------------------------------------------+
// | File:        RestartClient.h                                                                     |
// | Description: The tray app's side of the agent's restart socket (agent::RestartEndpoint).         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/client/Export.h"
#include "updraft/client/RestartPlan.h"
#include "updraft/io/Reactor.h"
#include "updraft/io/Timer.h"
#include "updraft/ipc/AsyncClient.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace updraft::client
{

// The tray app's side of the agent's restart socket (agent::RestartEndpoint). An agent whose owner has not turned
// restarts on has none: then this only looks again now and then. Everything runs on the reactor's thread.
class UPDRAFT_CLIENT_EXPORT RestartClient
{
public:
    using Changed = std::function<void(const std::optional<RestartPlan>& plan)>;
    RestartClient(io::Reactor& reactor, const std::string& agentName);
    RestartClient(const RestartClient&) = delete;
    RestartClient& operator=(const RestartClient&) = delete;

    void onChanged(Changed f) { m_changed = std::move(f); }

    void setEvery(std::chrono::milliseconds every) { m_every = every; }

    void start();
    void postpone(int minutes, std::function<void(const std::string& error)> done);

private:
    void tick();
    void got(const base::Json& restart);

    std::string m_name;
    io::Reactor& m_reactor;
    std::unique_ptr<ipc::AsyncClient> m_ipc;
    io::Timer m_timer;
    std::chrono::milliseconds m_every{ 15000 };
    Changed m_changed;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::client
