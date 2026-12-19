#pragma once
#include "../support/TestUtil.h"
#include "updraft/package/Package.h"
#include "updraft/core/QtText.h"
#include "updraft/uds/Compiler.h"

#include <QJsonDocument>
#include <QString>

// A tiny installer with one custom page, built from source text. Kept in a header: moc dislikes raw strings next to Q_OBJECT.
inline const char *customPageScript()
{
    return R"(Product "cp"
Name "Custom pages"
Version 1.0.0
InstallDir "$PROGRAMFILES/cp"
Var WHO
Var MODE
Var AGREE
Var DATADIR
Page welcome
Page custom "opts" "Options"
  Field text WHO "Your name" "anon" /required /pattern "[a-z]+"
  Field combo MODE "Mode" "fast" /options "fast|safe"
  Field check AGREE "I agree" "0" /required
  Field dir DATADIR "Data folder" "$INSTDIR/data"
PageEnd
Page instfiles
Page finish
Section "Main"
  FileWrite "$INSTDIR/answers.txt" "who=$WHO mode=$MODE agree=$AGREE data=$DATADIR"
SectionEnd
)";
}

inline const char *langStringScript()
{
    return R"UDS(Product "ls"
Name "Lang"
Version 1.0.0
InstallDir "$PROGRAMFILES/ls"
LangString GREETING en "Hello" de "Hallo" pt-br "Olá" fr "Bonjour $$USER"
Page directory
Section "S"
  FileWrite "$INSTDIR/g.txt" "$(GREETING)"
SectionEnd
)UDS";
}

inline QString hostTargetId()
{
#if defined(Q_OS_MACOS)
    return QSysInfo::currentCpuArchitecture() == u"arm64" ? QStringLiteral("macos-arm64") : QStringLiteral("macos-x64");
#elif defined(Q_OS_WIN)
    return QStringLiteral("windows-x64");
#else
    return QStringLiteral("linux-x64");
#endif
}

inline bool buildScriptPackage(const QByteArray &source, const QString &outPath, QString *why, const QString &payloadDir = QString(),
                               const QString &target = QString())
{
    using namespace updraft;
    uds::CompileOptions co;
    co.target = *uds::Target::parse(updraft::test::u8(target.isEmpty() ? hostTargetId() : target));
    co.payloadDir = updraft::test::u8(payloadDir);
    const auto r = uds::compileSource("cp.uds", source, co);
    if (!r.ok()) {
        QStringList l;
        for (const auto &d : r.diagnostics) l << QString::fromStdString(d.toString());
        *why = l.join('\n');
        return false;
    }
    pkg::PackageInfo info{1, r.program->product, r.program->version, co.target.id()};
    const auto b = pkg::Package::build((outPath).toStdString(), info, r.program->dump(), {}, (payloadDir).toStdString());
    if (!b) { *why = QString::fromStdString(b.error().message); return false; }
    return true;
}

inline bool buildScriptPackage(const QByteArray &source, const QString &outPath, std::string *why, const QString &payloadDir = QString(),
                               const QString &target = QString())
{
    QString w;
    const bool ok = buildScriptPackage(source, outPath, &w, payloadDir, target);
    *why = w.toStdString();
    return ok;
}

// Compile `source` and return all diagnostics as one string ("" when it compiles).
inline QString compileDiagnostics(const QByteArray &source)
{
    using namespace updraft;
    uds::CompileOptions co;
    co.target = *uds::Target::parse(updraft::test::u8(hostTargetId()));
    const auto r = uds::compileSource("t.uds", source, co);
    QStringList l;
    for (const auto &d : r.diagnostics) l << QString::fromStdString(d.toString());
    return l.join('\n');
}

// LangStrings used as UI text, and a file the test can lock: the run replaces it, which needs a restart to clean up.
inline const char *langPageScript()
{
    return R"UDS(Product "lp"
Name "LangPage"
Version 1.0.0
InstallDir "$PROGRAMFILES/lp"
Var WHO
LangString TITLE en "Options" de "Optionen"
LangString ASK en "Your name" de "Ihr Name"
Page custom "opts" "$(TITLE)"
  Field text WHO "$(ASK)" "anon"
PageEnd
Page instfiles
Page finish
Section "Main"
  SetOutPath "$INSTDIR"
  FileWrite "$INSTDIR/who.txt" "$WHO"
  File "app.txt"
SectionEnd
)UDS";
}

// A page whose validate function cross-checks two fields; the dotted page id exercises /PAGE parsing.
inline const char *validatePageScript()
{
    return R"UDS(Product "vp"
Name "Validate"
Version 1.0.0
InstallDir "$PROGRAMFILES/vp"
Var PORT
Var HOST
Page custom "net.opts" "Network" /validate CheckNet
  Field text HOST "Host" "localhost" /required
  Field text PORT "Port" "8080" /pattern "^[0-9]+$$"
PageEnd
Page instfiles
Function CheckNet
  Call CheckRange
FunctionEnd
Function CheckRange
  ${If} $PORT < 1024
    ${If} $HOST != "localhost"
      Abort "ports below 1024 only for localhost"
    ${EndIf}
  ${EndIf}
  ${If} $PORT > 65535
    Abort "port $PORT is out of range"
  ${EndIf}
FunctionEnd
Section "Main"
  FileWrite "$INSTDIR/net.txt" "$HOST:$PORT"
SectionEnd
)UDS";
}
