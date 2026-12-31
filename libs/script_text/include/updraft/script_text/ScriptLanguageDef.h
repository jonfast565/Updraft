// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptLanguageDef.h                                                                 |
// | Description: One language a run-script command can be written in: how it is recognised, where it |
// |              runs and exactly how it is run.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/script_text/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// One language a run-script command can be written in: how it is recognised, where it runs and exactly how it is run.
struct UPDRAFT_SCRIPT_TEXT_EXPORT ScriptLanguageDef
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
        std::string variable;
        std::string sub;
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

} // namespace updraft::fleet
