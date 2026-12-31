// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptLanguages.h                                                                   |
// | Description: The one table of script languages.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/script_text/Export.h"
#include "updraft/script_text/ScriptLanguageDef.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// The one table of script languages. The command parser, the agent, the console, updraftctl and the table in
// docs/fleet-console.md all read it, so they cannot disagree.
class UPDRAFT_SCRIPT_TEXT_EXPORT ScriptLanguages
{
public:
    struct UPDRAFT_SCRIPT_TEXT_EXPORT Detected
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
    // Why `id` would not run this body itself ("" = it does). perl hands a script whose #! line names another program
    // to that program.
    static std::string mismatch(std::string_view id, std::string_view body);

    static std::string withoutBom(std::string_view body);
    static std::string fileBytes(
        std::string_view id,
        std::string_view body); // what the agent writes: the body, after a byte order mark where the table says so

    // The interpreter, looked up only in the system's own folders and the fixed ones here, never on the caller's PATH.
    // "" if absent.
    static std::string locate(std::string_view id, const std::string& os);
    static std::string systemPath(const std::string& os); // the system's own folders, as a PATH
    // Program and arguments that run `file`; empty when the interpreter is not here.
    static std::vector<std::string> commandLine(std::string_view id, const std::string& file, const std::string& os);

    static std::string markdown(); // the table in docs/fleet-console.md

private:
    static std::vector<ScriptLanguageDef> makeTable();
    static std::string_view firstLine(std::string_view body);
    static std::vector<std::string> words(std::string_view s);
    static std::string baseName(const std::string& path);
    static std::vector<std::string> shebangWords(std::string_view body);
    static std::string withoutMinorVersion(std::string name);
    static Detected byShebang(const std::string& program);
    static std::string code(const std::string& s);
    static std::string codes(const std::vector<std::string>& items, const std::string& before = {});

    static std::vector<std::string> folders(const ScriptLanguageDef& def, const std::string& os);
};

} // namespace updraft::fleet
