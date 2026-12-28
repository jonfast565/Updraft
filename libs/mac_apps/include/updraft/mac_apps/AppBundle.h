// +--------------------------------------------------------------------------------------------------+
// | File:        AppBundle.h                                                                         |
// | Description: What a Mac application says about itself in its Info.plist.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/mac_apps/Export.h"

#include <optional>
#include <string>

namespace updraft::mac_apps
{

// What a Mac application says about itself in its Info.plist.
struct UPDRAFT_MAC_APPS_EXPORT AppBundle
{
    std::string identifier;
    std::string name;
    std::string version;
    std::string program; // the path of its executable; "" when it names none
    std::string picture; // of its icon file (.icns); the same

    // Read afresh each time. Nothing when it has no Info.plist or no identifier, and on any other system than macOS.
    static std::optional<AppBundle> read(const std::string& app);

    // Whether a program in it is running. Always false on any other system.
    static bool isOpen(const std::string& app);

    // Removes what the Finder noted on the files of a copy: no signature covers it, and the strict check refuses an
    // application that has it. False when `path` or something in it is neither a file, a folder nor a link.
    static bool dropFinderNotes(const std::string& path);
};

} // namespace updraft::mac_apps
