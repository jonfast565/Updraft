// +--------------------------------------------------------------------------------------------------+
// | File:        IpcSession.h                                                                        |
// | Description: An IPC client that calls a method and waits for the reply, keeping the events that  |
// |              came.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ipc/AsyncClient.h"
#include "Wait.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace updraft::test
{

class IpcSession
{
public:
    using Params = std::initializer_list<std::pair<std::string, base::Json>>;

    explicit IpcSession(io::Reactor& reactor)
        : m_client(reactor)
    {
        const auto onEvent = [this](const std::string& name, const base::Json&)
        {
            m_events.push_back(name);
        };

        m_client.onEvent(onEvent);
    }

    bool connectTo(const std::string& name) { return m_client.connect(name, &m_error); }

    const std::string& error() const { return m_error; }

    ipc::Reply callSync(const std::string& method, Params params = {}, int timeoutMs = 10000)
    {
        base::Json object = base::Json::Object();

        for (const auto& [k, v] : params)
        {
            object.set(k, v);
        }

        auto out = std::make_shared<std::optional<ipc::Reply>>(); // outlives a call that times out

        auto body = [out](ipc::Reply r)
        {
            *out = std::move(r);
        };

        m_client.call(method, object, std::move(body));

        const auto done = [&]
        {
            return out->has_value();
        };

        (void)Wait::waitFor(done, timeoutMs);
        return out->has_value() ? **out : ipc::Reply::fail("timed out");
    }

    // Whether an event of that name has come.
    bool heard(const std::string& name) const { return std::ranges::find(m_events, name) != m_events.end(); }

private:
    ipc::AsyncClient m_client;
    std::vector<std::string> m_events;
    std::string m_error;
};

} // namespace updraft::test
