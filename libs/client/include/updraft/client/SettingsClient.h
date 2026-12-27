// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsClient.h                                                                    |
// | Description: The window's side of the agent's settings socket (agent::SettingsEndpoint), which   |
// |              only shows them.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/client/Export.h"
#include "updraft/io/Reactor.h"
#include "updraft/io/Timer.h"
#include "updraft/ipc/AsyncClient.h"

#include <functional>
#include <memory>
#include <string>

namespace updraft::client
{

// The window's side of the agent's settings socket (agent::SettingsEndpoint), which only shows them. It looks for the
// agent now and then, since one starts again with its new settings. Everything runs on the reactor's thread.
class UPDRAFT_CLIENT_EXPORT SettingsClient
{
public:
    using Then = std::function<void(const ipc::Reply&)>;
    SettingsClient(io::Reactor& reactor, const std::string& agentName);
    SettingsClient(const SettingsClient&) = delete;
    SettingsClient& operator=(const SettingsClient&) = delete;

    void onChanged(std::function<void()> f)
    {
        m_changed = std::move(f);
    } // the connection, the settings, or why there are none

    void setEvery(std::chrono::milliseconds every) { m_every = every; }

    void start();
    void refresh();

    bool connected() const { return m_ipc != nullptr; }

    const base::Json& view() const { return m_view; } // as SettingsEndpoint has it; null before it came

    const std::string& problem() const { return m_problem; }

    // Whether an edit (SettingsEdit::dump) would be taken: {"problem": ""}. `then` always hears an answer, unless this
    // object goes first.
    void check(const base::Json& edit, Then then);

private:
    void tick();
    void lost();

    void tell()
    {
        if (m_changed)
        {
            m_changed();
        }
    }

    std::string m_name;
    std::string m_problem;
    io::Reactor& m_reactor;
    std::unique_ptr<ipc::AsyncClient> m_ipc;
    io::Timer m_timer;
    std::chrono::milliseconds m_every{ 3000 };
    base::Json m_view;
    std::function<void()> m_changed;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::client
