// +--------------------------------------------------------------------------------------------------+
// | File:        PolicySide.h                                                                        |
// | Description: The engine, as its PolicyDesk sees it.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/AgentEngine.h"
#include "updraft/agent/PolicyHost.h"
#include "updraft/agent/SoftwareIcons.h"

namespace updraft::agent
{

// The engine, as its PolicyDesk sees it.
class AgentEngine::PolicySide : public PolicyHost
{
public:
    explicit PolicySide(AgentEngine& engine)
        : m_engine(engine)
    {}

    std::string machineHash() const override { return m_engine.machineHash(); }

    base::TimePoint now() const override { return m_engine.m_voice.now(); }

    void record(const std::string& level, const std::string& message) override { m_engine.record(level, {}, message); }

    void log(const std::string& level, const std::string& message) override { m_engine.log(level, {}, message); }

    void event(const std::string& name, const base::Json& params) override { m_engine.emitEvent(name, params); }

    void trustTaken() override { m_engine.m_nearby->share(); }

    void catalogueTaken() override
    {
        m_engine.m_software->refresh();
        m_engine.m_icons->keepOnly(m_engine.m_catalogue->icons());
    }

    void apply(const Policy& policy) override { m_engine.applyPolicy(policy); }

    void checkAgain() override { m_engine.checkSoon(); }

    // After a check that failed, too: a fleet with nothing published yet still sees its machines, and what was queued
    // while the server was unreachable goes out.
    void checkEnding() override
    {
        m_engine.reportState();
        m_engine.m_link->flush();
    }

    void checkEnded() override
    {
        m_engine.m_inbox->settle();
        m_engine.emitEvent("checkFinished", base::Json::Object{});
        m_engine.m_voice.changed();
        m_engine.m_installs->pump();
        m_engine.idleWhenDone();
    }

private:
    AgentEngine& m_engine;
};

} // namespace updraft::agent
