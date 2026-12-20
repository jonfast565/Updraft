#pragma once
// Qt spellings of uds::Strings for the code that still speaks QString (the compiler and the interpreter until they are
// ported). Header-only; it goes away with its last caller.
#include "updraft/uds/Strings.h"

#include <QString>

namespace updraft::uds {

inline bool validateInterpolation(const QString &s, const std::function<bool(const QString &)> &onVar, QString *error)
{
    std::string e;
    const bool ok = Strings::validateInterpolation(s.toStdString(), [&](const std::string &n) { return onVar(QString::fromStdString(n)); }, &e);
    if (!ok && error) *error = QString::fromStdString(e);
    return ok;
}

inline std::optional<QString> interpolate(const QString &s, const std::function<std::optional<QString>(const QString &)> &lookup, QString *error)
{
    std::string e;
    const auto r = Strings::interpolate(s.toStdString(), [&](const std::string &n) -> std::optional<std::string> {
        const auto v = lookup(QString::fromStdString(n));
        return v ? std::optional<std::string>(v->toStdString()) : std::nullopt;
    }, &e);
    if (!r && error) *error = QString::fromStdString(e);
    return r ? std::optional<QString>(QString::fromStdString(*r)) : std::nullopt;
}

inline bool hasVariables(const QString &s) { return Strings::hasVariables(s.toStdString()); }

inline std::optional<QString> unescapeLiteral(const QString &s)
{
    const auto r = Strings::unescapeLiteral(s.toStdString());
    return r ? std::optional<QString>(QString::fromStdString(*r)) : std::nullopt;
}

inline QString normalizePath(const QString &p) { return QString::fromStdString(Strings::normalizePath(p.toStdString())); }
inline bool compareValues(const QString &op, const QString &a, const QString &b) { return Strings::compareValues(op.toStdString(), a.toStdString(), b.toStdString()); }
inline std::optional<bool> compareVersions(const QString &op, const QString &a, const QString &b)
{
    return Strings::compareVersions(op.toStdString(), a.toStdString(), b.toStdString());
}

} // namespace updraft::uds
