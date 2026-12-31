// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptLint.h                                                                        |
// | Description: Looks for likely mistakes in a script's text.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/script_text/Export.h"
#include "updraft/script_text/ScriptWarning.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// Looks for likely mistakes in a script's text. It reads the text only; nothing is run.
class UPDRAFT_SCRIPT_TEXT_EXPORT ScriptLint
{
public:
    // `platforms`: where the chosen machines run ("macos-arm64"), for the languages some of them do not have.
    static std::vector<ScriptWarning> check(std::string_view interpreter, std::string_view body,
                                            const std::vector<std::string>& platforms = {});
    static bool looksSecret(std::string_view line);

private:
    static constexpr std::size_t kMaxOfAKind = 3;

    static bool isWordChar(char c);
    static bool hasToken(std::string_view line, std::string_view prefix, std::size_t least); // `least` more behind it
    static std::size_t pastQuotes(std::string_view line, std::size_t i);                     // and spaces
    static bool valueFollows(std::string_view low, std::size_t end, bool isOption);
    static bool secretAfter(std::string_view low, std::string_view name);
    static bool knownToken(std::string_view line);
    static bool namedSecret(std::string_view line);
};

} // namespace updraft::fleet
