// +--------------------------------------------------------------------------------------------------+
// | File:        SourceLine.h                                                                        |
// | Description: One logical script line after comment stripping, continuation joining, macro        |
// |              expansion and `${DEFINE}` substitution.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_lang/Export.h"

#include <string>

namespace updraft::uds
{

// One logical script line after comment stripping, continuation joining, macro expansion and `${DEFINE}` substitution.
struct UPDRAFT_UDS_LANG_EXPORT SourceLine
{
    std::string text; // UTF-8
    int file = 0;
    int line = 0;
    int colOffset = 0; // columns (UTF-16 units) removed from the left (indent); approximate if text was rewritten
};

} // namespace updraft::uds
