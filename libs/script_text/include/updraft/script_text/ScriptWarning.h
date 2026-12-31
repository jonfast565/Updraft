// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptWarning.h                                                                     |
// | Description: Something about a script that is probably a mistake.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/script_text/Export.h"

#include <string>

namespace updraft::fleet
{

// Something about a script that is probably a mistake. Advice only: it never stops a push.
struct UPDRAFT_SCRIPT_TEXT_EXPORT ScriptWarning
{
    enum class Kind
    {
        LineEndings,
        Shebang,
        Platform,
        Hidden,
        Module,
        Secret
    };
    Kind kind;
    int line = 0;     // from 1; 0 = the whole script
    std::string text; // a sentence; never quotes what looks like a secret
};

} // namespace updraft::fleet
