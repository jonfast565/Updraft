// +--------------------------------------------------------------------------------------------------+
// | File:        Names.h                                                                             |
// | Description: What a name may look like, and which are taken.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScriptText.h"
#include "updraft/uds/ScriptWords.h"

#include <cstdlib>

namespace updraft::uds
{

// What a name may look like, and which are taken.
class Names
{
    using T = ScriptText;

public:
    static bool builtin(const std::string& u) { return T::has(ScriptWords::builtinVariables(), u); }

    static bool readOnly(const std::string& u) { return T::has(ScriptWords::readOnlyVariables(), u); }

    static bool isRegister(const std::string& u) // $0..$9, $R0..$R9
    {
        return (u.size() == 1 && T::asciiDigit(u[0])) || (u.size() == 2 && u[0] == 'R' && T::asciiDigit(u[1]));
    }

    // [A-Z_][A-Z0-9_]*: a variable or LangString name once upper-cased
    static bool upperIdent(const std::string& u);

    // A first character from `first`, the rest from `rest` (ASCII letters and digits, plus the extra characters given).
    static bool ascii(std::string_view s, bool firstDigit, std::string_view firstExtra, std::string_view restExtra);
};

} // namespace updraft::uds
