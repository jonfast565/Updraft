#pragma once
#include "updraft/uds_lang/Export.h"
#include "updraft/uds/Diagnostic.h"
#include "updraft/uds/Program.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds
{

struct UPDRAFT_UDS_LANG_EXPORT Target
{
    std::string os;          // windows | macos | linux
    std::string arch;        // x64 | arm64 | x86 | ppc
    std::string system = {}; // an old one: windows9x | windowsnt | macosx | macos9; "" = os itself
    static std::optional<Target> parse(std::string_view platformId); // "macos-arm64"

    std::string id() const { return (system.empty() ? os : system) + '-' + arch; }
};

struct UPDRAFT_UDS_LANG_EXPORT CompileOptions
{
    Target target
    {
        "linux",
        "x64"
    };
    std::string payloadDir;                     // File globs are resolved here; empty = syntax check only
    std::map<std::string, std::string> defines; // -D NAME=value
    std::string includeRoot;                    // compileFile defaults it to the script's directory
    std::function<std::optional<std::string>(const std::string& path)> readFile; // include reader override (tests)
};

struct UPDRAFT_UDS_LANG_EXPORT CompileResult
{
    std::optional<Program> program;
    std::vector<Diagnostic> diagnostics;

    bool ok() const { return program.has_value(); }
};

// Text is UTF-8.
UPDRAFT_UDS_LANG_EXPORT CompileResult compileSource(const std::string& name, std::string_view source,
                                                    const CompileOptions& opts);
UPDRAFT_UDS_LANG_EXPORT CompileResult compileFile(const std::string& path, const CompileOptions& opts);

// Compiles for windows, macos and linux (x64) and merges the diagnostics (deduplicated).
UPDRAFT_UDS_LANG_EXPORT std::vector<Diagnostic> lintSource(const std::string& name, std::string_view source,
                                                           CompileOptions opts);
UPDRAFT_UDS_LANG_EXPORT std::vector<Diagnostic> lintFile(const std::string& path, const CompileOptions& opts);

// Names the runtime provides (used for compile-time variable validation).
UPDRAFT_UDS_LANG_EXPORT bool isBuiltinVariable(const std::string& upperName);
UPDRAFT_UDS_LANG_EXPORT bool isReadOnlyVariable(const std::string& upperName);

} // namespace updraft::uds
