#pragma once
// QString spellings of base::TrustedPath for code that still speaks Qt.
#include "updraft/base/TrustedPath.h"

#include <QString>

namespace updraft {

inline bool isTrustedPath(const QString &path, QString *why)
{
    std::string w;
    const bool ok = base::TrustedPath::isTrusted(path.toStdString(), &w);
    if (!ok && why) *why = QString::fromStdString(w);
    return ok;
}

inline bool isOwnedByUs(const QString &path) { return base::TrustedPath::isOwnedByUs(path.toStdString()); }

inline bool makePrivateDir(const QString &dir, int posixMode, QString *why)
{
    std::string w;
    const bool ok = base::TrustedPath::makePrivateDir(dir.toStdString(), posixMode, &w);
    if (!ok && why) *why = QString::fromStdString(w);
    return ok;
}

} // namespace updraft
