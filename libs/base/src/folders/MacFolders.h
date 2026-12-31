// +--------------------------------------------------------------------------------------------------+
// | File:        MacFolders.h                                                                        |
// | Description: macOS: Library, beside the system's and in the account's own home folder, whatever  |
// |              $HOME says.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/AppFolders.h"

#include <string>

namespace updraft::base
{

// macOS: Library, beside the system's and in the account's own home folder, whatever $HOME says.
class MacFolders : public AppFolders
{
public:
    using AppFolders::AppFolders;

    std::string systemState() const override { return std::string("/Library/Application Support/") + kProgram; }

    std::string systemLogs() const override { return std::string("/Library/Logs/") + kProgram; }

    std::string systemSocket() const override { return "/var/run/updraft.sock"; }

    std::string userData() const override { return owner() + "/Library/Application Support"; }

    std::string userCache() const override { return owner() + "/Library/Caches"; }

private:
    std::string owner() const { return account().home.empty() ? home() : account().home; }
};

} // namespace updraft::base
