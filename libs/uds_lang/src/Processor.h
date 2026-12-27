// +--------------------------------------------------------------------------------------------------+
// | File:        Processor.h                                                                         |
// | Description: The script preprocessor: includes, defines, macros and conditionals, within fixed   |
// |              limits.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CondFrame.h"
#include "Macro.h"
#include "Str.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Lexer.h"
#include "updraft/uds/PreprocessOptions.h"
#include "updraft/uds/PreprocessResult.h"

#include <set>

namespace updraft::uds
{

class Processor
{
    using U16 = std::u16string;
    using U16View = std::u16string_view;

public:
    static const std::set<U16>& reserved();

private:
    static constexpr int kMaxIncludeDepth = 16;
    static constexpr int kMaxMacroDepth = 16;
    static constexpr int kMaxLines = 200000;
    static constexpr std::size_t kMaxFileBytes = 4 * 1024 * 1024;
    static constexpr std::size_t kMaxLineChars = 65536;

public:
    Processor(const PreprocessOptions& o, PreprocessResult& r)
        : opts(o),
          res(r)
    {
        for (const auto& [k, v] : o.defines)
        {
            defines[Str::u16(k)] = Str::u16(v);
        }
    }

    void run(const std::string& name, std::string_view src);

private:
    const PreprocessOptions& opts;
    PreprocessResult& res;
    std::map<U16, U16> defines;
    std::map<U16, Macro> macros;
    std::vector<CondFrame> conds;
    bool collecting = false;
    U16 macroName;
    Macro macroDef;
    int macroFile = 0;
    int macroLine = 0;
    int totalLines = 0;
    int macroDepth = 0;
    bool aborted = false;

    int addFile(const std::string& name, int parent, int parentLine)
    {
        res.files.push_back({ name, parent, parentLine });
        return int(res.files.size()) - 1;
    }

    void error(int file, int line, int col, U16View msg)
    {
        res.diagnostics.push_back(res.make(file, line, col, Diagnostic::Severity::Error, Str::u8(msg)));
    }

    void error(int file, int line, int col, const std::string& msg)
    {
        res.diagnostics.push_back(res.make(file, line, col, Diagnostic::Severity::Error, msg));
    }

    void warn(int file, int line, int col, U16View msg)
    {
        res.diagnostics.push_back(res.make(file, line, col, Diagnostic::Severity::Warning, Str::u8(msg)));
    }

    bool active() const { return conds.empty() || conds.back().active; }

    static U16 num(long long n) { return Str::u16(std::to_string(n)); }

    static U16 decode(std::string_view b)
    {
        if (b.substr(0, 3) == "\xEF\xBB\xBF")
        {
            b.remove_prefix(3);
        }

        return base::Text::toUtf16(b);
    }

    U16 substitute(const U16& line, int file, int ln);

    bool substituteOnce(const U16& line, U16* out) const; // false: there was nothing to put in

    // What the ${NAME} at `at` stands for, and where its '}' is; null: nothing known is there.
    const U16* defineAt(const U16& line, std::size_t at, std::size_t* end) const;

    void emitLine(const U16& text, int file, int line, int off);

    std::optional<std::string> loadInclude(const std::string& fromName, const U16& target16, std::string* resolved,
                                           std::string* err);

    void processText(int file, const U16& text, int depth);

    static int indentOf(const U16& line);

    // Lines that only affect conditional state while skipping.
    static bool isConditional(const U16& first)
    {
        return first == u"!if" || first == u"!ifdef" || first == u"!ifndef" || first == u"!else" || first == u"!endif";
    }

    // Collects a !macro body; true when the line was taken.
    bool collect(const U16& t, int file, int ln);

    void handleLine(int file, int ln, int off, const U16& logical, int depth);

    using Toks = std::vector<Lexer::Token16>;

    static U16 arg(const Toks& toks, std::size_t i) { return i < toks.size() ? toks[i].text : U16(); }

    void directive(int file, int ln, int off, const Toks& toks, int depth);

    void define(int file, int ln, const Toks& toks);

    void ifLine(int file, int ln, const Toks& toks);

    void elseLine(int file, int ln);

    void include(int file, int ln, const Toks& toks, int depth);

    void beginMacro(int file, int ln, const Toks& toks);

    void insertMacro(int file, int ln, int off, const Toks& toks, int depth);
};

} // namespace updraft::uds
