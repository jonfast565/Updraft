// +--------------------------------------------------------------------------------------------------+
// | File:        NetbootCommand.h                                                                    |
// | Description: Profiles for the boot server to serve from now on; the last result comes when every |
// |              machine has called back.                                                            |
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

class NetbootDesk;

// Profiles for the boot server to serve from now on; the last result comes when every machine has called back.
class NetbootCommand : public BackgroundCommand
{
public:
    explicit NetbootCommand(const std::unique_ptr<NetbootDesk>& netboot)
        : m_netboot(netboot)
    {}

    std::vector<fleet::CommandAction> actions() const override { return { fleet::CommandAction::Netboot }; }

private:
    std::string refusal(const CommandOrder& order) const override;
    bool start(const CommandOrder& order) override;

    const std::unique_ptr<NetbootDesk>& m_netboot;
};

} // namespace updraft::agent
