// +--------------------------------------------------------------------------------------------------+
// | File:        KeeperHost.h                                                                        |
// | Description: The keeper's side of the Mac: files and the clock, and nothing that a client does.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Mac9Files.h"

#include <string>

namespace updraft::macos9
{

// The keeper's side of the Mac: files and the clock, and nothing that a client does.
class KeeperHost : public Mac9Files
{
public:
    std::string platform() const override { return UPDRAFT_PLATFORM; }

    std::string machineName() const override { return {}; }

    std::string refusal(const InstallerSpec&, const std::string&) const override { return "The keeper runs none"; }

    legacy::RunResult run(const legacy::RunRequest&) override
    {
        return { legacy::RunResult::End::NotStarted, -1, "The keeper runs none" };
    }
};

} // namespace updraft::macos9
