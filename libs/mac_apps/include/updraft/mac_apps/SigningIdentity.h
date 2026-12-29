// +--------------------------------------------------------------------------------------------------+
// | File:        SigningIdentity.h                                                                   |
// | Description: The certificates from Apple in this Mac's keychain that software for other people   |
// |              can be signed with.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/mac_apps/Export.h"

#include <string>
#include <vector>

namespace updraft::mac_apps
{

// The certificates from Apple in this Mac's keychain that software for other people can be signed with.
class UPDRAFT_MAC_APPS_EXPORT SigningIdentity
{
public:
    enum class For
    {
        Package, // "Developer ID Installer": a .pkg
        Image    // "Developer ID Application": a disk image
    };

    static std::vector<std::string> all(); // their names, asked of the keychain; empty on other systems
    static std::vector<std::string> of(For what, const std::vector<std::string>& names);
    static std::vector<std::string> read(const std::string& toolOutput); // of "security find-identity"
    static std::string teamOf(const std::string& name); // "Developer ID Installer: Acme (AB12CD34EF)" -> its team
    static std::string signImage(const std::string& image, const std::string& name); // "" or why not
};

} // namespace updraft::mac_apps
