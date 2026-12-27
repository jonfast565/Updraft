// +--------------------------------------------------------------------------------------------------+
// | File:        Preprocessor.h                                                                      |
// | Description: The UDS preprocessor: !define/!undef, !if/!ifdef/!ifndef/!else/!endif, !include,    |
// |              !macro/!insertmacro, !error, !warning, ${NAME} substitution, comments and           |
// |              continuation lines.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/Diagnostic.h"
#include "updraft/uds/PreprocessOptions.h"
#include "updraft/uds/PreprocessResult.h"
#include "updraft/uds_lang/Export.h"

#include <string>
#include <string_view>

namespace updraft::uds
{

// The UDS preprocessor: !define/!undef, !if/!ifdef/!ifndef/!else/!endif, !include, !macro/!insertmacro, !error,
// !warning, ${NAME} substitution, comments and continuation lines. Source bytes are UTF-8 (invalid sequences become
// U+FFFD, a leading BOM is dropped); line lengths and columns are counted in UTF-16 units.
class UPDRAFT_UDS_LANG_EXPORT Preprocessor
{
public:
    static PreprocessResult run(const std::string& mainName, std::string_view mainSource,
                                const PreprocessOptions& opts);
    // Names reserved for the compiler's own `${...}` keywords; they are never substituted.
    static bool isReservedConstant(const std::string& name);
};

} // namespace updraft::uds
