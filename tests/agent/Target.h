// +--------------------------------------------------------------------------------------------------+
// | File:        Target.h                                                                            |
// | Description: Hands packages commands to a runner, for the first result.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/BackgroundCommand.h"
#include "updraft/agent_work/PackageRunner.h"

#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;

// Hands packages commands to a runner, for the first result.
class Target : public BackgroundCommand
{
public:
    explicit Target(PackageRunner& r)
        : m_r(r)
    {}

    std::vector<fleet::CommandAction> actions() const override { return { fleet::CommandAction::Packages }; }

private:
    std::string refusal(const CommandOrder& o) const override { return m_r.refusal(o.command.packages); }

    bool start(const CommandOrder& o) override { return m_r.start(o.command.id, o.command.packages); }

    bool waits(const std::string& id) const override { return m_r.waits(id); }

    PackageRunner& m_r;
};
