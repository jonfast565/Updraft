// +--------------------------------------------------------------------------------------------------+
// | File:        CompileResult.h                                                                     |
// | Description: The compiled script, if there is one, and the errors and warnings found.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/Diagnostic.h"
#include "updraft/uds/Program.h"
#include "updraft/uds_lang/Export.h"

#include <optional>
#include <vector>

namespace updraft::uds
{

struct UPDRAFT_UDS_LANG_EXPORT CompileResult
{
    std::optional<Program> program;
    std::vector<Diagnostic> diagnostics;

    bool ok() const { return program.has_value(); }
};

} // namespace updraft::uds
