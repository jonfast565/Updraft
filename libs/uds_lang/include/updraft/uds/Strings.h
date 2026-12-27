// +--------------------------------------------------------------------------------------------------+
// | File:        Strings.h                                                                           |
// | Description: The $ variables and escapes of script strings, including safe expansion into        |
// |              command lines.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_lang/Export.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

// `$`-interpolation used by every string argument of a script.
//   $NAME / $(NAME)  variable (case-insensitive)      $$  literal $
//   $\n $\r $\t $\" $\' $\` $\\                        escapes  (a bare backslash is never an escape)
// Text is UTF-8. Variable names are ASCII letters, digits and '_', reported in upper case.
namespace updraft::uds
{

class UPDRAFT_UDS_LANG_EXPORT Strings
{
public:
    using Lookup = std::function<std::optional<std::string>(const std::string& name)>;

    // Calls `onVar(UPPERCASE_NAME)` for each reference; returns false (and sets *error) on a bad escape, a stray `$`,
    // or when onVar returns false.
    static bool validateInterpolation(std::string_view s, const std::function<bool(const std::string&)>& onVar,
                                      std::string* error);
    // Expands references via `lookup`. Returns nullopt (and sets *error) for an unknown variable or bad escape.
    static std::optional<std::string> interpolate(std::string_view s, const Lookup& lookup, std::string* error);
    // The same for a command line (base::Process::splitCommand): what a variable holds is a part of one word, whatever
    // is in it. In "quotes" its own quotes are written so that they stay text; outside, it is quoted when it needs to
    // be.
    static std::optional<std::string> interpolateCommand(std::string_view s, const Lookup& lookup, std::string* error);
    // "" or why a variable in this command line can't be given to the batch file it starts: cmd.exe reads the words
    // once more, and there no quoting is safe for some characters. `raw` is the text before, `line` after.
    static std::string batchProblem(std::string_view raw, std::string_view line, const Lookup& lookup);
    // A command line of a script as Windows stores and reads it: as it is, unless a quotation mark is where the two
    // read it differently (inside a word, as text, or after a backslash).
    static std::string windowsCommand(const std::string& line);
    static bool hasVariables(std::string_view s); // a real $NAME reference (not $$ or an escape)
    static std::optional<std::string> unescapeLiteral(std::string_view s); // for strings without variables
    // Both '/' and '\' are accepted in scripts; this makes them '/'.
    static std::string normalizePath(std::string_view p);
    // Numeric when both sides are 64-bit integers (surrounding whitespace allowed), else byte-wise text order.
    // op: == != < <= > >=
    static bool compareValues(std::string_view op, std::string_view a, std::string_view b);
    // Semver comparison: V== V!= V< V<= V> V>=. nullopt when either side is not a valid version.
    static std::optional<bool> compareVersions(std::string_view op, std::string_view a, std::string_view b);

private:
    static std::optional<long long> integer(std::string_view s);
    static bool byOp(std::string_view op, int cmp, std::string_view prefix, bool* known);
    static bool readsTheSame(const std::string& line);
    static std::string windowsWord(const std::string& word);
};

} // namespace updraft::uds
