// +--------------------------------------------------------------------------------------------------+
// | File:        MsiSteps.h                                                                          |
// | Description: What the client's own .msi (installer/updraft-old.wxs) cannot do itself, so it runs |
// |              the client for it.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <string>

namespace updraft::legacy
{

class Host;

// What the client's own .msi (installer/updraft-old.wxs) cannot do itself, so it runs the client for it.
class UPDRAFT_LEGACY_EXPORT MsiSteps
{
public:
    static constexpr const char* kIn = "package-in"; // PACKAGE CONFIG
    static constexpr const char* kOut = "package-out";

    // Keeps the package, to go back to, and joins a fleet with that config.jsn unless the computer has settings. "" as
    // `config`: with none. "" or why the installation has to end.
    static std::string in(Host& host, const std::string& folder, const std::string& package, const std::string& config);
    // Settings and history stay.
    static void out(Host& host, const std::string& folder);
};

} // namespace updraft::legacy
