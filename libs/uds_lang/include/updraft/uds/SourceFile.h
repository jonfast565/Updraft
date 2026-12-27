// +--------------------------------------------------------------------------------------------------+
// | File:        SourceFile.h                                                                        |
// | Description: A file that went into a script, with the file and line that included it.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_lang/Export.h"

#include <string>

namespace updraft::uds
{

struct UPDRAFT_UDS_LANG_EXPORT SourceFile
{
    std::string name;
    int parent = -1; // index of the including file
    int parentLine = 0;
};

} // namespace updraft::uds
