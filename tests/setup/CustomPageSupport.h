// +--------------------------------------------------------------------------------------------------+
// | File:        CustomPageSupport.h                                                                 |
// | Description: The source of a tiny installer with one custom page, shared by the setup suites.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/ListOps.h"
#include "support/Sys.h"
#include "support/TestUtil.h"
#include "updraft/base/Text.h"
#include "updraft/package/Package.h"
#include "updraft/package/PackageInfo.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Target.h"

#include <string>
#include <vector>

// A tiny installer with one custom page, built from source text, shared by the setup suites.
inline const char* customPageScript()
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

inline const char* langStringScript()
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

inline std::string hostTargetId()
{
#if defined(__APPLE__)
    return ::updraft::test::Sys::cpuArchitecture() == "arm64" ? std::string("macos-arm64") : std::string("macos-x64");
#elif defined(_WIN32)
    return std::string("windows-x64");
#else
    return std::string("linux-x64");
#endif
}

inline bool buildScriptPackage(const std::string& source, const std::string& outPath, std::string* why,
                               const std::string& payloadDir = std::string(), const std::string& target = std::string())
{
    using namespace updraft;
    uds::CompileOptions co;
    co.target = *uds::Target::parse(target.empty() ? hostTargetId() : target);
    co.payloadDir = payloadDir;
    const auto compiled = uds::compileSource("cp.uds", source, co);

    if (!compiled.ok())
    {
        std::string text;

        for (const auto& d : compiled.diagnostics)
        {
            text += (text.empty() ? "" : "\n") + d.toString();
        }

        *why = text;

        return false;
    }

    pkg::PackageInfo info{ 1, compiled.program->product, compiled.program->version, co.target.id() };
    const auto built = pkg::Package::build((outPath), info, compiled.program->dump(), {}, (payloadDir));
    if (!built)
    {
        *why = built.error().message;

        return false;
    }

    return true;
}

// Compile `source` and return all diagnostics as one string ("" when it compiles).
inline std::string compileDiagnostics(const std::string& source)
{
    using namespace updraft;
    uds::CompileOptions co;
    co.target = *uds::Target::parse(hostTargetId());
    const auto compiled = uds::compileSource("t.uds", source, co);
    std::vector<std::string> list;

    for (const auto& d : compiled.diagnostics)
    {
        ::updraft::test::ListOps::append(list, { d.toString() });
    }

    return ::updraft::base::Text::join(list, std::string(1, '\n'));
}

// LangStrings used as UI text, and a file the test can lock: the run replaces it, which needs a restart to clean up.
inline const char* langPageScript()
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
inline const char* validatePageScript()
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
