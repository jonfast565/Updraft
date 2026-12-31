// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseSide.h                                                                       |
// | Description: The engine, as its ReleaseDesk sees it.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/AgentEngine.h"
#include "updraft/agent/ReleaseHost.h"

namespace updraft::agent
{

// The engine, as its ReleaseDesk sees it.
class AgentEngine::ReleaseSide : public ReleaseHost
{
public:
    explicit ReleaseSide(AgentEngine& engine)
        : m_engine(engine)
    {}

    std::string machineHash() const override;
    base::TimePoint now() const override;
    const ProductConfig* productConfig(const std::string& product) const override;
    std::vector<ProductConfig> products() const override;
    bool mayChange(const std::string& product) const override;
    bool enqueue(const InstallSpec& spec, std::string* err) override;
    bool install(const std::string& product, const std::string& version, std::string* err) override;
    void reevaluate() override;
    void record(const std::string& level, const std::string& product, const std::string& message) override;
    void log(const std::string& level, const std::string& product, const std::string& message) override;
    void event(const std::string& name, const base::Json& params) override;
    void changed() override;

private:
    AgentEngine& m_engine;
};

} // namespace updraft::agent
