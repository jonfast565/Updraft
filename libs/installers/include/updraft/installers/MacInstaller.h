// +--------------------------------------------------------------------------------------------------+
// | File:        MacInstaller.h                                                                      |
// | Description: Writes a .pkg for Apple's Installer, with Apple's own tools, so on a Mac only.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/Export.h"
#include "updraft/installers/Job.h"
#include "updraft/installers/Layout.h"

#include <string>

namespace updraft::installers
{

// Writes a .pkg for Apple's Installer, with Apple's own tools, so on a Mac only. A newer one replaces an older one and
// removes the files that are gone. An application is always put where the package says, never over a copy elsewhere.
class UPDRAFT_INSTALLERS_EXPORT MacInstaller
{
public:
    static std::string write(const Layout& layout, const std::string& file, const Job& job = {}); // "" or why not

private:
    static std::string distribution(const Layout& layout, std::string* why);
};

} // namespace updraft::installers
