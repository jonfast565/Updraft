// +--------------------------------------------------------------------------------------------------+
// | File:        Token.h                                                                             |
// | Description: One word, number, string or sign of compliance rule text, with its place.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Export.h"

#include <string>

namespace updraft::fleet
{

struct UPDRAFT_RULE_LANG_EXPORT Token
{
    enum Kind
    {
        Word,
        Number,
        Version,
        String,
        Op,
        LParen,
        RParen,
        Colon,
        Comment,
        Error
    };

    Kind kind = Error;
    // UTF-16 units
    int offset = 0;
    int length = 0;
    std::string text; // for strings, the unescaped content
};

} // namespace updraft::fleet
