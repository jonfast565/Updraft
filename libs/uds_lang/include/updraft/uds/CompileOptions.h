// +--------------------------------------------------------------------------------------------------+
// | File:        CompileOptions.h                                                                    |
// | Description: What a script is compiled for and from: target, payload folder, defines and include |
// |              root.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/Target.h"
#include "updraft/uds_lang/Export.h"

#include <functional>
#include <map>
#include <optional>
#include <string>

namespace updraft::uds
{

struct UPDRAFT_UDS_LANG_EXPORT CompileOptions
{
    Target target
    {
        "linux",
        "x64"
    };
    std::string payloadDir;                     // File globs are resolved here; empty = syntax check only
    std::map<std::string, std::string> defines; // -D NAME=value
    std::string includeRoot;                    // compileFile defaults it to the script's directory
    std::function<std::optional<std::string>(const std::string& path)> readFile; // include reader override (tests)
};

} // namespace updraft::uds
