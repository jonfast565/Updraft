// +--------------------------------------------------------------------------------------------------+
// | File:        PackagesCommand.h                                                                   |
// | Description: Packages of the operating system, one command at a time; the last result says what  |
// |              is installed now.                                                                   |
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

class PackageDesk;

// Packages of the operating system, one command at a time; the last result says what is installed now.
class PackagesCommand : public BackgroundCommand
{
public:
    explicit PackagesCommand(const std::unique_ptr<PackageDesk>& packages)
        : m_packages(packages)
    {}

    std::vector<fleet::CommandAction> actions() const override { return { fleet::CommandAction::Packages }; }

private:
    std::string refusal(const CommandOrder& order) const override;
    bool start(const CommandOrder& order) override;
    bool waits(const std::string& command) const override;

    const std::unique_ptr<PackageDesk>& m_packages;
};

} // namespace updraft::agent
