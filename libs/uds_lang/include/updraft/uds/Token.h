// +--------------------------------------------------------------------------------------------------+
// | File:        Token.h                                                                             |
// | Description: One token of a script line as the public lexer gives it, unquoted and with its      |
// |              column.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_lang/Export.h"

#include <string>

namespace updraft::uds
{

struct UPDRAFT_UDS_LANG_EXPORT Token
{
    std::string text; // UTF-8; quotes removed, escapes ($\n ...) left for interpolation
    bool startsQuoted = false;
    int col = 1; // 1-based, within the logical line, in UTF-16 units (what editors and old diagnostics count)
};

} // namespace updraft::uds
