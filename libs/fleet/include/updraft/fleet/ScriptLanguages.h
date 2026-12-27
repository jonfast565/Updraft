#pragma once
#include "updraft/fleet/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// One language a run-script command can be written in: how it is recognised, where it runs and exactly how it is run.
struct UPDRAFT_FLEET_EXPORT ScriptLanguageDef
{
    enum class Eol
    {
        Lf,
        Crlf
    };

    // A folder on Windows that only administrators can write to: an environment variable and what follows it. A last
    // part ending in * is the newest folder of that name ("Python3*").
    struct Place
    {
        std::string variable, sub;
    };

    std::string id;                      // the interpreter's name in commands and in the owner's `scripts.interpreters`
    std::string name;                    // for people: "Bash"
    std::vector<std::string> extensions; // lower case, without the dot; the first is the one new files get
    std::vector<std::string> shebangs;   // the program names a #! line may use
    std::vector<std::string> platforms;  // macos, linux, windows
    std::string program;                 // the executable, without .exe
    std::string windowsProgram;          // when it is called something else there
    std::vector<Place> windowsPlaces;    // looked in after the system's own folders
    std::vector<std::string> before;     // the arguments before the file; the script's own come after it
    std::string fileName;                // what the agent calls the script in its private folder
    Eol eol = Eol::Lf;                   // what a new script gets, and what the interpreter expects
    bool utf8Bom = false;                // the agent writes a byte order mark first (the one thing it ever adds)
    std::string missingCode;             // the refusal when it is not installed: a-z and '-', at most 24 characters
    std::string shebangWord;             // not empty: a #! line without this word would not be run by this language
    std::string lineComment;             // what comments out a line

    bool runsOn(std::string_view os) const; // "macos"; also takes "macos-arm64"
    std::string platformNames() const;      // "macOS, Linux"
};

// The one table of script languages. The command parser, the agent, the console, updraftctl and the table in
// docs/fleet-console.md all read it, so they cannot disagree.
class UPDRAFT_FLEET_EXPORT ScriptLanguages
{
public:
    struct UPDRAFT_FLEET_EXPORT Detected
    {
        enum class By
        {
            Nothing,
            Shebang,
            Extension,
            UnknownShebang,
            UnknownExtension
        };
        std::string id; // empty unless a shebang or an extension named one
        By by = By::Nothing;
        std::string what;           // the program or extension it went by
        std::string reason() const; // "its first line names bash", "it ends in .pl"
    };

    static const std::vector<ScriptLanguageDef>& all();
    static const ScriptLanguageDef* find(std::string_view id);
    static const std::vector<std::string>& ids();
    static std::string displayName(std::string_view id); // the id itself when it is not known

    // The first line decides, then the extension: a file called x.sh that starts with #!/bin/bash is bash.
    static Detected detect(std::string_view fileName, std::string_view body);
    static std::string shebangProgram(std::string_view body); // "bash" for "#!/usr/bin/env -S bash -e"; "" without one
    static bool shebangHasOptions(std::string_view body); // the agent runs a fixed argument list, so they are not used
    // Why `id` would not run this body itself ("" = it does). perl hands a script whose #! line names another program to that program.
    static std::string mismatch(std::string_view id, std::string_view body);

    static std::string withoutBom(std::string_view body);
    static std::string fileBytes(
        std::string_view id,
        std::string_view body); // what the agent writes: the body, after a byte order mark where the table says so

    // The interpreter, looked up only in the system's own folders and the fixed ones here, never on the caller's PATH. "" if absent.
    static std::string locate(std::string_view id, const std::string& os);
    static std::string systemPath(const std::string& os); // the system's own folders, as a PATH
    // Program and arguments that run `file`; empty when the interpreter is not here.
    static std::vector<std::string> commandLine(std::string_view id, const std::string& file, const std::string& os);

    static std::string markdown(); // the table in docs/fleet-console.md

private:
    static std::vector<std::string> folders(const ScriptLanguageDef& def, const std::string& os);
};

} // namespace updraft::fleet
