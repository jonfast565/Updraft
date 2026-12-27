// +--------------------------------------------------------------------------------------------------+
// | File:        PreprocessResult.h                                                                  |
// | Description: A script after preprocessing: its lines with where each came from, the defines and  |
// |              the diagnostics.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/Diagnostic.h"
#include "updraft/uds/SourceFile.h"
#include "updraft/uds/SourceLine.h"
#include "updraft/uds_lang/Export.h"

#include <map>
#include <string>
#include <vector>

namespace updraft::uds
{

struct UPDRAFT_UDS_LANG_EXPORT PreprocessResult
{
    std::vector<SourceLine> lines;
    std::vector<SourceFile> files;
    std::vector<Diagnostic> diagnostics;
    std::map<std::string, std::string> defines; // final define table (diagnostics/tests)

    Diagnostic make(int file, int line, int col, Diagnostic::Severity sev, const std::string& msg) const;
};

} // namespace updraft::uds
