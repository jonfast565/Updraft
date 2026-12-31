// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseSide.h                                                                       |
// | Description: The engine, as its ReleaseDesk sees it.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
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

    std::string machineHash() const override { return m_engine.machineHash(); }

    base::TimePoint now() const override { return m_engine.m_voice.now(); }

    const ProductConfig* productConfig(const std::string& product) const override
    {
        return m_engine.m_software->products().find(product);
    }

    std::vector<ProductConfig> products() const override { return m_engine.m_software->products().all(); }

    bool mayChange(const std::string& product) const override
    {
        return m_engine.m_software->products().managed(product) ||
               m_engine.m_catalogue->grant(product, m_engine.m_voice.now());
    }

    bool enqueue(const InstallSpec& spec, std::string* err) override { return m_engine.enqueue(spec, err); }

    bool install(const std::string& product, const std::string& version, std::string* err) override
    {
        return m_engine.install(product, version, err);
    }

    void reevaluate() override { m_engine.reevaluate(); }

    void record(const std::string& level, const std::string& product, const std::string& message) override
    {
        m_engine.record(level, product, message);
    }

    void log(const std::string& level, const std::string& product, const std::string& message) override
    {
        m_engine.log(level, product, message);
    }

    void event(const std::string& name, const base::Json& params) override { m_engine.emitEvent(name, params); }

    void changed() override { m_engine.m_voice.changed(); }

private:
    AgentEngine& m_engine;
};

} // namespace updraft::agent
