#pragma once
#include "updraft/uds_lang/Export.h"
#include "updraft/uds/Diagnostic.h"
#include "updraft/uds/Program.h"

#include <QByteArray>
#include <QMap>
#include <QString>
#include <functional>
#include <optional>
#include <vector>

namespace updraft::uds {

struct UPDRAFT_UDS_LANG_EXPORT Target {
    QString os;    // windows | macos | linux
    QString arch;  // x64 | arm64 | x86
    static std::optional<Target> parse(const QString &platformId); // "macos-arm64"
    QString id() const { return os + u'-' + arch; }
};

struct UPDRAFT_UDS_LANG_EXPORT CompileOptions {
    Target target{QStringLiteral("linux"), QStringLiteral("x64")};
    QString payloadDir;                        // File globs are resolved here; empty = syntax check only
    QMap<QString, QString> defines;            // -D NAME=value
    QString includeRoot;                       // compileFile defaults it to the script's directory
    std::function<std::optional<QByteArray>(const QString &)> readFile; // include reader override (tests)
};

struct UPDRAFT_UDS_LANG_EXPORT CompileResult {
    std::optional<Program> program;
    std::vector<Diagnostic> diagnostics;
    bool ok() const { return program.has_value(); }
};

UPDRAFT_UDS_LANG_EXPORT CompileResult compileSource(const QString &name, const QByteArray &source, const CompileOptions &opts);
UPDRAFT_UDS_LANG_EXPORT CompileResult compileFile(const QString &path, const CompileOptions &opts);

// Compiles for windows, macos and linux (x64) and merges the diagnostics (deduplicated).
UPDRAFT_UDS_LANG_EXPORT std::vector<Diagnostic> lintSource(const QString &name, const QByteArray &source, CompileOptions opts);
UPDRAFT_UDS_LANG_EXPORT std::vector<Diagnostic> lintFile(const QString &path, const CompileOptions &opts);

// Names the runtime provides (used for compile-time variable validation).
UPDRAFT_UDS_LANG_EXPORT bool isBuiltinVariable(const QString &upperName);
UPDRAFT_UDS_LANG_EXPORT bool isReadOnlyVariable(const QString &upperName);

} // namespace updraft::uds
