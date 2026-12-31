#include "updraft/agent/Voice.h"

#include "updraft/agent_config/AgentConfig.h"
#include "updraft/state/StateDb.h"

#include <utility>

namespace updraft::agent
{

Voice::Voice(const AgentConfig& config, StateDb& db)
    : m_config(config),
      m_db(db)
{}

void Voice::record(const std::string& level, const std::string& product, const std::string& message)
{
    m_db.addEvent(level, product, message);
    said(level, product, message);
}

void Voice::log(const std::string& level, const std::string& product, const std::string& message)
{
    if (m_config.log.keeps(level))
    {
        m_db.addEvent(level, product, message);
    }

    said(level, product, message);
}

void Voice::said(const std::string& level, const std::string& product, const std::string& message)
{
    event("log", base::Json().set("level", level).set("product", product).set("message", message));

    if (m_also)
    {
        m_also(level, product, message);
    }
}

// A copy: a listener may add or remove listeners while it runs.
void Voice::event(const std::string& name, const base::Json& params)
{
    const auto listeners = m_listeners;
    for (const auto& [id, listener] : listeners)
    {
        listener(name, params);
    }
}

void Voice::changed()
{
    event("stateChanged", m_state ? m_state() : base::Json(base::Json::Object{}));
}

void Voice::idle()
{
    const auto listeners = m_idleListeners;
    for (const auto& [id, listener] : listeners)
    {
        listener();
    }
}

int Voice::listen(Listener listener)
{
    m_listeners.emplace(m_next, std::move(listener));
    return m_next++;
}

int Voice::listenIdle(std::function<void()> listener)
{
    m_idleListeners.emplace(m_next, std::move(listener));
    return m_next++;
}

void Voice::removeListener(int id)
{
    m_listeners.erase(id);
    m_idleListeners.erase(id);
}

} // namespace updraft::agent
