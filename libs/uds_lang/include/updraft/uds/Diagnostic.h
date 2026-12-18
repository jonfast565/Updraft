#pragma once
#include "updraft/uds_lang/Export.h"
#include <QList>
#include <QString>
#include <QStringList>

namespace updraft::uds {

struct UPDRAFT_UDS_LANG_EXPORT Diagnostic {
    enum class Severity { Error, Warning };
    Severity severity = Severity::Error;
    QString file;
    int line = 0;
    int col = 0;                 // 1-based; approximate when defines/continuations changed the line
    QString message;
    QStringList includedFrom;    // "file:line" chain, innermost first

    // "file:line:col: error: message" (+ "  included from ..." lines)
    QString toString() const;
};

inline bool hasErrors(const QList<Diagnostic> &d)
{
    for (const auto &x : d)
        if (x.severity == Diagnostic::Severity::Error)
            return true;
    return false;
}

} // namespace updraft::uds
