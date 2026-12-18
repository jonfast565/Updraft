#pragma once
#include "updraft/uds_lang/Export.h"
#include <QString>
#include <functional>
#include <optional>

// `$`-interpolation used by every string argument of a script.
//   $NAME / $(NAME)  variable (case-insensitive)      $$  literal $
//   $\n $\r $\t $\" $\' $\` $\\                        escapes  (a bare backslash is never an escape)
namespace updraft::uds {

// Calls `onVar(UPPERCASE_NAME)` for each reference; returns false (and sets *error) on a bad escape,
// a stray `$`, or when onVar returns false.
UPDRAFT_UDS_LANG_EXPORT bool validateInterpolation(const QString &s, const std::function<bool(const QString &)> &onVar, QString *error);

// Expands references via `lookup`. Returns nullopt (and sets *error) for an unknown variable or bad escape.
UPDRAFT_UDS_LANG_EXPORT std::optional<QString> interpolate(const QString &s,
                                   const std::function<std::optional<QString>(const QString &)> &lookup,
                                   QString *error);

UPDRAFT_UDS_LANG_EXPORT bool hasVariables(const QString &s);              // contains a real $NAME reference (not $$ or an escape)
UPDRAFT_UDS_LANG_EXPORT std::optional<QString> unescapeLiteral(const QString &s); // for strings without variables

// Normalises path separators for the host: both '/' and '\' are accepted in scripts.
UPDRAFT_UDS_LANG_EXPORT QString normalizePath(const QString &p);

// Numeric when both sides are integers, else string comparison. op: == != < <= > >=
UPDRAFT_UDS_LANG_EXPORT bool compareValues(const QString &op, const QString &a, const QString &b);
// Semver comparison: V== V!= V< V<= V> V>=. Returns nullopt when either side is not a valid version.
UPDRAFT_UDS_LANG_EXPORT std::optional<bool> compareVersions(const QString &op, const QString &a, const QString &b);

} // namespace updraft::uds
