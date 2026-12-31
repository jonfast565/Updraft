// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsFolders.h                                                                    |
// | Description: Windows: ProgramData and the account's local application data.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/AppFolders.h"

#include <string>

namespace updraft::base
{

// Windows: ProgramData and the account's local application data. Its socket is the name of a pipe.
class WindowsFolders : public AppFolders
{
public:
    using AppFolders::AppFolders;

    std::string systemState() const override;
    std::string userData() const override;

    std::string userCache() const override { return userData() + "/cache"; }

    std::string systemSocket() const override { return "updraft-system"; }

    std::string userSocket() const override { return "updraft-user-" + variable("USERNAME"); }
};

} // namespace updraft::base
