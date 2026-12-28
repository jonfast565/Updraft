// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptError.h                                                                       |
// | Description: On a classic Mac, gets the number and message of an AppleScript's own error.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AppleScript.h"

#include <AppleEvents.h>
#include <Events.h>
#include <cstddef>
#include <string>

namespace updraft::macos9
{

class ScriptError
{
    static constexpr long kScriptError = -1753; // errOSAScriptError: the script's own error, asked for with ScriptError

public:
    static long number(AppleScript& as, long result)
    {
        short code = 0;

        return result == kScriptError && read(as, 'errn', 'shor', &code, sizeof code) == sizeof code ? code : result;
    }

    static std::string message(AppleScript& as)
    {
        char text[200];

        return std::string(text, read(as, 'errs', typeChar, text, sizeof text));
    }

private:
    static std::size_t read(AppleScript& as, OSType what, DescType type, void* to, std::size_t max);
};

} // namespace updraft::macos9
