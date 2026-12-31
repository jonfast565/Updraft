// +--------------------------------------------------------------------------------------------------+
// | File:        VmCommand.h                                                                         |
// | Description: Virtual machines; one output line for each, then the last result.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/BackgroundCommand.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::agent
{

class VmDesk;

// Virtual machines; one output line for each, then the last result.
class VmCommand : public BackgroundCommand
{
public:
    explicit VmCommand(const std::unique_ptr<VmDesk>& vms)
        : m_vms(vms)
    {}

    std::vector<fleet::CommandAction> actions() const override { return { fleet::CommandAction::Vm }; }

private:
    std::string refusal(const CommandOrder& order) const override;
    bool start(const CommandOrder& order) override;

    const std::unique_ptr<VmDesk>& m_vms;
};

} // namespace updraft::agent
