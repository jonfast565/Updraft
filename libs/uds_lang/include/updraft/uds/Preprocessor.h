#pragma once
#include "updraft/uds_lang/Export.h"
#include "updraft/uds/Diagnostic.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::uds
{

struct UPDRAFT_UDS_LANG_EXPORT SourceFile
{
    std::string name;
    int parent = -1; // index of the including file
    int parentLine = 0;
};

// One logical script line after comment stripping, continuation joining, macro expansion and `${DEFINE}` substitution.
struct UPDRAFT_UDS_LANG_EXPORT SourceLine
{
    std::string text; // UTF-8
    int file = 0;
    int line = 0;
    int colOffset = 0; // columns (UTF-16 units) removed from the left (indent); approximate if text was rewritten
};

struct UPDRAFT_UDS_LANG_EXPORT PreprocessOptions
{
    std::map<std::string, std::string> defines; // -D NAME=value and predefined OS/ARCH
    std::string includeRoot;                    // !include must stay below this directory (empty: includes disabled)
    // Reads an include by resolved path. Default: reads from disk (canonicalised, size-capped).
    std::function<std::optional<std::string>(const std::string& path)> readFile;
};

struct UPDRAFT_UDS_LANG_EXPORT PreprocessResult
{
    std::vector<SourceLine> lines;
    std::vector<SourceFile> files;
    std::vector<Diagnostic> diagnostics;
    std::map<std::string, std::string> defines; // final define table (diagnostics/tests)

    Diagnostic make(int file, int line, int col, Diagnostic::Severity sev, const std::string& msg) const;
};

// The UDS preprocessor: !define/!undef, !if/!ifdef/!ifndef/!else/!endif, !include, !macro/!insertmacro, !error,
// !warning, ${NAME} substitution, comments and continuation lines. Source bytes are UTF-8 (invalid sequences become
// U+FFFD, a leading BOM is dropped); line lengths and columns are counted in UTF-16 units.
class UPDRAFT_UDS_LANG_EXPORT Preprocessor
{
public:
    static PreprocessResult run(const std::string& mainName, std::string_view mainSource,
                                const PreprocessOptions& opts);
    // Names reserved for the compiler's own `${...}` keywords; they are never substituted.
    static bool isReservedConstant(const std::string& name);
};

} // namespace updraft::uds
