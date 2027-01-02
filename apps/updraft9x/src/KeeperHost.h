// +--------------------------------------------------------------------------------------------------+
// | File:        KeeperHost.h                                                                        |
// | Description: What the window and the keeper need for their mark (legacy::KeeperMark): files and  |
// |              the clock.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NtFeatures.h"
#include "updraft/legacy/Host.h"

#include <string>
#include <windows.h>

namespace updraft::win9x
{

// What the window and the keeper need for their mark (legacy::KeeperMark): files and the clock. The client itself does
// the work, in a program of its own.
class KeeperHost : public legacy::Host
{
public:
    legacy::Paths paths() const override { return legacy::Paths(legacy::Paths::Style::Windows); }

    std::string platform() const override { return UPDRAFT_PLATFORM; }

    std::string machineName() const override { return {}; }

    std::int64_t uptimeMilliseconds() const override { return std::int64_t(GetTickCount()); }

    bool makeFolder(const std::string&) override { return false; }

    std::string refusal(const InstallerSpec&, const std::string&) const override { return "The keeper runs none"; }

    legacy::RunResult run(const legacy::RunRequest&) override
    {
        return { legacy::RunResult::End::NotStarted, -1, "The keeper runs none" };
    }
};

} // namespace updraft::win9x
