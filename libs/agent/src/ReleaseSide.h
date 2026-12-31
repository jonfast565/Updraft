// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseSide.h                                                                       |
// | Description: The agent as the ReleaseDesk sees it.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "InstallOrders.h"
#include "Rounds.h"
#include "software/ProductList.h"
#include "updraft/agent/Catalogue.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent/ReleaseHost.h"
#include "updraft/agent/SoftwareDesk.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent/Voice.h"
#include "updraft/agent_install/InstallDesk.h"

#include <memory>

namespace updraft::agent
{

// The agent as the ReleaseDesk sees it.
class ReleaseSide : public ReleaseHost
{
public:
    struct Around
    {
        Voice& voice;
        TrustKeeper& trust;
        SoftwareDesk& software;
        Catalogue& catalogue;
        InstallOrders& orders;
        InstallDesk& installs;
        Rounds& rounds;
    };

    explicit ReleaseSide(const Around& around)
        : m_around(around)
    {}

    std::string machineHash() const override { return m_around.trust.machineHash(); }

    base::TimePoint now() const override { return m_around.voice.now(); }

    const ProductConfig* productConfig(const std::string& product) const override
    {
        return m_around.software.products().find(product);
    }

    std::vector<ProductConfig> products() const override { return m_around.software.products().all(); }

    bool mayChange(const std::string& product) const override
    {
        return m_around.software.products().managed(product) || m_around.catalogue.grant(product, m_around.voice.now());
    }

    bool enqueue(const InstallSpec& spec, std::string* err) override { return m_around.installs.enqueue(spec, err); }

    bool install(const std::string& product, const std::string& version, std::string* err) override
    {
        return m_around.orders.take(Chosen::By::Person, product, version, err);
    }

    void reevaluate() override { m_around.rounds.reevaluate(); }

    void record(const std::string& level, const std::string& product, const std::string& message) override
    {
        m_around.voice.record(level, product, message);
    }

    void log(const std::string& level, const std::string& product, const std::string& message) override
    {
        m_around.voice.log(level, product, message);
    }

    void event(const std::string& name, const base::Json& params) override { m_around.voice.event(name, params); }

    void changed() override { m_around.voice.changed(); }

private:
    const Around m_around;
};

} // namespace updraft::agent
