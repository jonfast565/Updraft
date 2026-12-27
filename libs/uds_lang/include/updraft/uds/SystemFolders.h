// +--------------------------------------------------------------------------------------------------+
// | File:        SystemFolders.h                                                                     |
// | Description: Folders no install script may remove or move as a whole, whatever it computed: the  |
// |              system's own, those that hold everybody's programs or settings, and people's home   |
// |              folders.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_lang/Export.h"

#include <string>
#include <string_view>

namespace updraft::uds
{

// Folders no install script may remove or move as a whole, whatever it computed: the system's own, those that hold
// everybody's programs or settings, and people's home folders. Written with '/', cleaned.
class UPDRAFT_UDS_LANG_EXPORT SystemFolders
{
public:
    static bool isOne(std::string_view path); // one of them, or a folder that one of them is in

private:
    static bool sameName(const std::string& known, const std::string& name);
};

} // namespace updraft::uds
