// +--------------------------------------------------------------------------------------------------+
// | File:        Target.h                                                                            |
// | Description: A target that hands packages commands to a runner, for the executor's first result. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandTarget.h"
#include "updraft/agent_work/PackageRunner.h"

#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;

// A target that hands packages commands to a runner, for the executor's first result.
class Target : public CommandTarget
{
public:
    explicit Target(PackageRunner& r)
        : m_r(r)
    {}

    void checkNow() override {}

    void setPaused(bool) override {}

    std::string deferralReason() const override { return {}; }

    std::vector<std::string> productNames() const override { return {}; }

    void acceptLicense(const std::string&, const std::string&) override {}

    bool install(const std::string&, const std::string&) override { return false; }

    bool rollback(const std::string&, const std::string&) override { return false; }

    std::string packagesRefusal(const fleet::Packages& p) const override { return m_r.refusal(p); }

    bool startPackages(const fleet::Command& c) override { return m_r.start(c.id, c.packages); }

    bool packagesWait(const std::string& id) const override { return m_r.waits(id); }

private:
    PackageRunner& m_r;
};
