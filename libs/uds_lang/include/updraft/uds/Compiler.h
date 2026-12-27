// +--------------------------------------------------------------------------------------------------+
// | File:        Compiler.h                                                                          |
// | Description: Compiles and lints install scripts from text or a file.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/CompileResult.h"
#include "updraft/uds/Diagnostic.h"
#include "updraft/uds_lang/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds
{

// Text is UTF-8.
UPDRAFT_UDS_LANG_EXPORT CompileResult compileSource(const std::string& name, std::string_view source,
                                                    const CompileOptions& opts);

UPDRAFT_UDS_LANG_EXPORT CompileResult compileFile(const std::string& path, const CompileOptions& opts);
// Compiles for windows, macos and linux (x64) and merges the diagnostics (deduplicated).
UPDRAFT_UDS_LANG_EXPORT std::vector<Diagnostic> lintSource(const std::string& name, std::string_view source,
                                                           CompileOptions opts);

UPDRAFT_UDS_LANG_EXPORT std::vector<Diagnostic> lintFile(const std::string& path, const CompileOptions& opts);
// Names the runtime provides (used for compile-time variable validation).
UPDRAFT_UDS_LANG_EXPORT bool isBuiltinVariable(const std::string& upperName);

UPDRAFT_UDS_LANG_EXPORT bool isReadOnlyVariable(const std::string& upperName);

} // namespace updraft::uds
