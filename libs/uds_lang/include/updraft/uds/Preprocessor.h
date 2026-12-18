#pragma once
#include "updraft/uds_lang/Export.h"
#include "updraft/uds/Diagnostic.h"

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QString>
#include <functional>
#include <optional>

namespace updraft::uds {

struct UPDRAFT_UDS_LANG_EXPORT SourceFile {
    QString name;
    int parent = -1;      // index of the including file
    int parentLine = 0;
};

// One logical script line after comment stripping, continuation joining, macro expansion and
// `${DEFINE}` substitution.
struct UPDRAFT_UDS_LANG_EXPORT SourceLine {
    QString text;
    int file = 0;
    int line = 0;
    int colOffset = 0;    // columns removed from the left (indent); approximate if text was rewritten
};

struct UPDRAFT_UDS_LANG_EXPORT PreprocessOptions {
    QMap<QString, QString> defines;      // -D NAME=value and predefined OS/ARCH
    QString includeRoot;                 // !include must stay below this directory (empty: includes disabled)
    // Reads an include by resolved path. Default: reads from disk (canonicalised, size-capped).
    std::function<std::optional<QByteArray>(const QString &path)> readFile;
};

struct UPDRAFT_UDS_LANG_EXPORT PreprocessResult {
    QList<SourceLine> lines;
    QList<SourceFile> files;
    QList<Diagnostic> diagnostics;
    QMap<QString, QString> defines;      // final define table (diagnostics/tests)

    Diagnostic make(int file, int line, int col, Diagnostic::Severity sev, const QString &msg) const;
};

// Names reserved for the compiler's own `${...}` keywords; they are never substituted.
UPDRAFT_UDS_LANG_EXPORT bool isReservedConstant(const QString &name);

UPDRAFT_UDS_LANG_EXPORT PreprocessResult preprocess(const QString &mainName, const QByteArray &mainSource, const PreprocessOptions &opts);

} // namespace updraft::uds
