// +--------------------------------------------------------------------------------------------------+
// | File:        Instr.h                                                                             |
// | Description: Compiled script (".udsc"): versioned JSON, flat instruction lists, all control flow |
// |              lowered to jumps.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/uds_lang/Export.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::uds
{

// Compiled script (".udsc"): versioned JSON, flat instruction lists, all control flow lowered to jumps.
// Compiled for one target platform; platform branches that do not apply are not present.
struct UPDRAFT_UDS_LANG_EXPORT Instr
{
    std::string op; // canonical op name ("File", "StrCpy", "__jf", "__jmp", "Call", "Return", ...)
    std::vector<std::string>
        // uninterpolated; output-variable args hold the bare UPPERCASE name; label args hold the target index ("" =
        // none)
        args;
    std::map<std::string, std::vector<std::string>> flags; // lower-case flag name -> values
    base::Json data;                                       // File: array of entries; __jf: condition tree
    int target = -1;                                       // __jmp/__jf: instruction index, Call: function index
    int line = 0;
    int file = 0; // index into Program::sources
    bool nofail = false;

    base::Json toJson() const;
    static std::optional<Instr> fromJson(const base::Json& o, std::string* err);
};

} // namespace updraft::uds
