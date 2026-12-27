// +--------------------------------------------------------------------------------------------------+
// | File:        PreprocessOptions.h                                                                 |
// | Description: The defines and the include folder that a script is preprocessed with.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_lang/Export.h"

#include <functional>
#include <map>
#include <optional>
#include <string>

namespace updraft::uds
{

struct UPDRAFT_UDS_LANG_EXPORT PreprocessOptions
{
    std::map<std::string, std::string> defines; // -D NAME=value and predefined OS/ARCH
    std::string includeRoot;                    // !include must stay below this directory (empty: includes disabled)
    // Reads an include by resolved path. Default: reads from disk (canonicalised, size-capped).
    std::function<std::optional<std::string>(const std::string& path)> readFile;
};

} // namespace updraft::uds
