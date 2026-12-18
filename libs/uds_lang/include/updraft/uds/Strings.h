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
namespace updraft::uds {

class UPDRAFT_UDS_LANG_EXPORT Strings {
public:
    using Lookup = std::function<std::optional<std::string>(const std::string &name)>;

    // Calls `onVar(UPPERCASE_NAME)` for each reference; returns false (and sets *error) on a bad escape, a stray `$`,
    // or when onVar returns false.
    static bool validateInterpolation(std::string_view s, const std::function<bool(const std::string &)> &onVar, std::string *error);
    // Expands references via `lookup`. Returns nullopt (and sets *error) for an unknown variable or bad escape.
    static std::optional<std::string> interpolate(std::string_view s, const Lookup &lookup, std::string *error);
    static bool hasVariables(std::string_view s);                        // a real $NAME reference (not $$ or an escape)
    static std::optional<std::string> unescapeLiteral(std::string_view s); // for strings without variables
    // Both '/' and '\' are accepted in scripts; this makes them '/'.
    static std::string normalizePath(std::string_view p);
    // Numeric when both sides are 64-bit integers (surrounding whitespace allowed), else byte-wise text order.
    // op: == != < <= > >=
    static bool compareValues(std::string_view op, std::string_view a, std::string_view b);
    // Semver comparison: V== V!= V< V<= V> V>=. nullopt when either side is not a valid version.
    static std::optional<bool> compareVersions(std::string_view op, std::string_view a, std::string_view b);
};

} // namespace updraft::uds
