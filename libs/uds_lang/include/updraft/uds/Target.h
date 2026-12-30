// +--------------------------------------------------------------------------------------------------+
// | File:        Target.h                                                                            |
// | Description: The operating system and processor a script is compiled for, old systems included.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_lang/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::uds
{

struct UPDRAFT_UDS_LANG_EXPORT Target
{
    std::string os;          // windows | macos | linux | haiku | riscos
    std::string arch;        // x64 | arm64 | x86 | ppc
    std::string system = {}; // an old one: windows9x | windowsnt | macosx | macos9 | riscos; "" = os itself
    static std::optional<Target> parse(std::string_view platformId); // "macos-arm64"

    std::string id() const { return (system.empty() ? os : system) + '-' + arch; }
};

} // namespace updraft::uds
