#pragma once
#include "updraft/uds_lang/Export.h"
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>

namespace updraft::uds {

// Compile-time metadata for every command the compiler accepts. The runtime implementation
// lives in the interpreter (one function per entry; a test asserts the two stay in sync).
struct UPDRAFT_UDS_LANG_EXPORT OpSpec {
    QString name;
    int minArgs = 0;
    int maxArgs = 0;                    // positional args after flags are removed; -1 = unlimited
    QMap<QString, int> flags;           // lower-case flag -> number of following value args (0 or 1); `/name=value` also accepted
    QList<int> outVars;                 // positions holding a variable name (not interpolated)
    QList<int> labels;                  // positions holding a label (resolved to an instruction index)
    QStringList platforms;              // empty = all; else subset of windows/macos/linux
    bool mutating = true;               // skipped (and described) in --dry-run
    bool requiresSD = false;            // MessageBox: /SD is mandatory
};

namespace optable {
UPDRAFT_UDS_LANG_EXPORT const OpSpec *find(const QString &name);          // case-insensitive
UPDRAFT_UDS_LANG_EXPORT QList<OpSpec> all();
UPDRAFT_UDS_LANG_EXPORT bool isControl(const QString &lowerName);          // handled by the compiler itself (Goto, Call, ...)
UPDRAFT_UDS_LANG_EXPORT QStringList controlKeywords();                    // the same set, lower case (editor grammars)
}

} // namespace updraft::uds
