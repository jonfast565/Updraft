// +--------------------------------------------------------------------------------------------------+
// | File:        PolicySide.h                                                                        |
// | Description: The engine, as its PolicyDesk sees it.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/AgentEngine.h"
#include "updraft/agent/PolicyHost.h"

namespace updraft::agent
{

// The engine, as its PolicyDesk sees it.
class AgentEngine::PolicySide : public PolicyHost
{
public:
    explicit PolicySide(AgentEngine& engine)
        : m_engine(engine)
    {}

    std::string machineHash() const override;
    base::TimePoint now() const override;
    void record(const std::string& level, const std::string& message) override;
    void log(const std::string& level, const std::string& message) override;
    void event(const std::string& name, const base::Json& params) override;
    void trustTaken() override;
    void catalogueTaken() override;
    void apply(const Policy& policy) override;
    void checkAgain() override;
    void checkEnding() override;
    void checkEnded() override;

private:
    AgentEngine& m_engine;
};

} // namespace updraft::agent
