// +--------------------------------------------------------------------------------------------------+
// | File:        RegistryKey.h                                                                       |
// | Description: The name of a key in the Windows registry, as Updraft writes it down:               |
// |              "HKLM\\Software\\X".                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <string>
#include <string_view>

namespace updraft::base
{

// The name of a key in the Windows registry, as Updraft writes it down: "HKLM\\Software\\X".
class UPDRAFT_BASE_EXPORT RegistryKey
{
public:
    // '/' counts as '\\', and those around the path go. "" for another hive than HKLM, HKCU and HKCR, and for a path
    // that is none.
    static std::string normal(std::string_view hive, std::string_view path);
};

} // namespace updraft::base
