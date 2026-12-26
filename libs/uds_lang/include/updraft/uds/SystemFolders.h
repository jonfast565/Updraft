#pragma once
#include "updraft/uds_lang/Export.h"

#include <string>
#include <string_view>

namespace updraft::uds {

// Folders no install script may remove or move as a whole, whatever it computed: the system's own, those that hold
// everybody's programs or settings, and people's home folders. Written with '/', cleaned.
class UPDRAFT_UDS_LANG_EXPORT SystemFolders {
public:
    static bool isOne(std::string_view path);   // one of them, or a folder that one of them is in
};

} // namespace updraft::uds
