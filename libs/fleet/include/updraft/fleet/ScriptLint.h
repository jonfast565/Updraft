#pragma once
#include "updraft/fleet/Export.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// Something about a script that is probably a mistake. Advice only: it never stops a push.
struct UPDRAFT_FLEET_EXPORT ScriptWarning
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

// Looks for likely mistakes in a script's text. It reads the text only; nothing is run.
class UPDRAFT_FLEET_EXPORT ScriptLint
{
public:
    // `platforms`: where the chosen machines run ("macos-arm64"), for the languages some of them do not have.
    static std::vector<ScriptWarning> check(std::string_view interpreter, std::string_view body,
                                            const std::vector<std::string>& platforms = {});
    static bool looksSecret(std::string_view line);

private:
    static constexpr std::size_t kMaxOfAKind = 3;
};

// Asks an interpreter on this computer whether the script's syntax is right, in a mode that runs none of it. Languages
// without such a mode (Perl's -c runs BEGIN blocks; cmd and AppleScript have none) are not checked.
class UPDRAFT_FLEET_EXPORT ScriptSyntax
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
    static std::string whyNot(std::string_view interpreter, std::string_view body);
};

// Short scripts to start from: each is complete, harmless and prints something.
struct UPDRAFT_FLEET_EXPORT ScriptTemplate
{
    std::string interpreter, name, body;
    static const std::vector<ScriptTemplate>& all();
    static std::vector<ScriptTemplate> of(std::string_view interpreter);
};

} // namespace updraft::fleet
