// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptSyntax.h                                                                      |
// | Description: Asks an interpreter on this computer whether the script's syntax is right, in a     |
// |              mode that runs none of it.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Environment.h"
#include "updraft/script_text/Export.h"

#include <functional>
#include <string>
#include <string_view>

namespace updraft::fleet
{

// Asks an interpreter on this computer whether the script's syntax is right, in a mode that runs none of it. Languages
// without such a mode (Perl's -c runs BEGIN blocks; cmd and AppleScript have none) are not checked.
class UPDRAFT_SCRIPT_TEXT_EXPORT ScriptSyntax
{
public:
    enum class State
    {
        Ok,
        Problems,
        NotChecked
    };

    struct Result
    {
        State state = State::NotChecked;
        std::string text;    // the interpreter's own words, or why it was not checked
        std::string checker; // "Bash", "PowerShell 7"
    };

    static bool hasMode(std::string_view interpreter);
    // Blocks for up to 15 seconds; call it off the GUI thread.
    static Result check(std::string_view interpreter, std::string_view body,
                        const std::function<bool()>& cancelled = {});

private:
    static base::Environment plainEnvironment(const std::string& os);
    static bool hasWord(const std::string& lower, std::string_view word);

    static std::string whyNot(std::string_view interpreter, std::string_view body);
    // The interpreter's program here, "" when there is none. *id becomes that of the one that stands in for it.
    static std::string programFor(std::string* id, const std::string& os);
    static void judge(int exitCode, const std::string& output, const std::string& file, Result* result);
};

} // namespace updraft::fleet
