#include "updraft/uds/Preprocessor.h"
#include "updraft/uds/Lexer.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <filesystem>
#include <set>

namespace updraft::uds
{

using base::Text;
using U16 = std::u16string;
using U16View = std::u16string_view;

namespace
{

constexpr int kMaxIncludeDepth = 16;
constexpr int kMaxMacroDepth = 16;
constexpr int kMaxLines = 200000;
constexpr std::size_t kMaxFileBytes = 4 * 1024 * 1024;
constexpr std::size_t kMaxLineChars = 65536;

const std::set<U16>& reserved()
{
    static const std::set<U16> s =
    {
        u"If", u"ElseIf", u"Else", u"EndIf", u"While", u"EndWhile", u"ForEach", u"EndForEach", u"IsWindows", u"IsMacOS",
        u"IsLinux", u"IsHaiku", u"FileExists", u"DirExists", u"Silent"
    };

    return s;
}

// UTF-16 helpers with the meaning Qt's strings gave them.
class Str
{
public:
    static U16 u16(std::string_view s) { return Text::toUtf16(s); }

    static std::string u8(U16View s) { return Text::fromUtf16(s); }

    static U16 trimmed(U16View s) { return U16(Lexer::trimmed(s)); }

    static bool startsWith(U16View s, U16View p) { return s.substr(0, p.size()) == p; }

    // ASCII letters only: directive names are ASCII, and macro names now fold ASCII case only.
    static U16 lower(U16View s)
    {
        U16 o(s);

        for (char16_t& c : o)
        {
            if (c >= u'A' && c <= u'Z')
            {
                c = char16_t(c - u'A' + u'a');
            }
        }

        return o;
    }

    // Up to the first ASCII blank (what QRegularExpression("\\s") splits on without Unicode properties).
    static U16 firstWord(U16View s)
    {
        std::size_t i = 0;

        while (i < s.size() && !(s[i] == u' ' || (s[i] >= u'\t' && s[i] <= u'\r')))
        {
            ++i;
        }

        return U16(s.substr(0, i));
    }

    static U16 replaceAll(U16 s, U16View from, U16View to)
    {
        if (from.empty())
        {
            return s;
        }

        for (std::size_t at = s.find(from); at != U16::npos; at = s.find(from, at + to.size()))
        {
            s.replace(at, from.size(), to);
        }

        return s;
    }

    static std::vector<U16> lines(U16View s)
    {
        std::vector<U16> out;
        std::size_t start = 0;

        for (std::size_t nl = s.find(u'\n'); nl != U16::npos; nl = s.find(u'\n', start))
        {
            out.emplace_back(s.substr(start, nl - start));
            start = nl + 1;
        }

        out.emplace_back(s.substr(start));
        return out;
    }
};

// Include paths as QDir/QFileInfo treated them: '/' separated, cleaned, canonical when they exist.
class IncludePath
{
public:
    // QFileInfo::path(): the folder part, "." when there is none.
    static std::string folderOf(const std::string& file)
    {
        const std::size_t slash = file.rfind('/');

        if (slash == std::string::npos)
        {
            return ".";
        }

        return slash == 0 ? "/" : file.substr(0, slash);
    }

    static bool isAbsolute(const std::string& p)
    {
        if (!p.empty() && p[0] == '/')
        {
            return true;
        }

#ifdef _WIN32
        return p.size() >= 2 && std::isalpha(static_cast<unsigned char>(p[0])) && p[1] == ':';
#else
        return false;
#endif
    }

    // QDir::cleanPath: no empty or "." parts, ".." folded into its parent where there is one, no trailing '/'.
    static std::string clean(const std::string& path)
    {
        if (path.empty())
        {
            return path;
        }

        const bool abs = path[0] == '/';
        std::vector<std::string> parts;

        for (const std::string& p : Text::split(path, '/'))
        {
            if (p.empty() || p == ".")
            {
                continue;
            }

            if (p == ".." && !parts.empty() && parts.back() != "..")
            {
                parts.pop_back();
                continue;
            }

            if (p == ".." && abs && parts.empty())
            {
                continue; // nothing above the root
            }

            parts.push_back(p);
        }

        const std::string joined = Text::join(parts, "/");

        if (abs)
        {
            return "/" + joined;
        }

        return joined.empty() ? "." : joined;
    }

    static std::string canonical(const std::string& path)
    {
        std::error_code ec;
        const auto c = std::filesystem::canonical(base::Fs::path(path), ec);
        return ec ? std::string() : base::Fs::utf8(c.generic_u8string()); // '/' on Windows too
    }
};

struct Macro
{
    std::vector<U16> params;

    struct L
    {
        U16 text;
        int file, line;
    };

    std::vector<L> body;
};

struct CondFrame
{
    bool parentActive;
    bool active; // this branch emits
    bool taken;  // some branch already taken
    bool seenElse = false;
    int line;
};

class Processor
{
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

    void run(const std::string& name, std::string_view src)
    {
        const int idx = addFile(name, -1, 0);
        processText(idx, decode(src), 0);

        if (!conds.empty())
        {
            error(idx, conds.back().line, 1, u"!if without matching !endif");
        }

        if (collecting)
        {
            error(macroFile, macroLine, 1, u"!macro '" + macroName + u"' without matching !macroend");
        }

        for (const auto& [k, v] : defines)
        {
            res.defines[Str::u8(k)] = Str::u8(v);
        }
    }

private:
    const PreprocessOptions& opts;
    PreprocessResult& res;
    std::map<U16, U16> defines;
    std::map<U16, Macro> macros;
    std::vector<CondFrame> conds;
    bool collecting = false;
    U16 macroName;
    Macro macroDef;
    int macroFile = 0, macroLine = 0;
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

        return Text::toUtf16(b);
    }

    U16 substitute(const U16& line, int file, int ln)
    {
        U16 cur = line;

        for (int pass = 0; pass < 8; ++pass)
        {
            U16 out;
            bool changed = false;

            for (std::size_t i = 0; i < cur.size(); ++i)
            {
                if (cur[i] == u'$' && i + 1 < cur.size() && cur[i + 1] == u'{')
                {
                    const std::size_t end = cur.find(u'}', i + 2);
                    if (end != U16::npos)
                    {
                        const U16 name = cur.substr(i + 2, end - i - 2);
                        const auto def = defines.find(name);
                        if (!reserved().contains(name) && def != defines.end())
                        {
                            out += def->second;
                            i = end;
                            changed = true;
                            continue;
                        }
                    }
                }
                else if (cur[i] == u'$' && i + 1 < cur.size() && cur[i + 1] == u'$')
                {
                    out += cur.substr(i, 2); // keep $$ intact
                    ++i;
                    continue;
                }

                out += cur[i];
            }

            cur = std::move(out);

            if (!changed)
            {
                return cur;
            }
        }

        error(file, ln, 1, u"define substitution did not converge (recursive !define?)");
        return cur;
    }

    void emitLine(const U16& text, int file, int line, int off)
    {
        if (++totalLines > kMaxLines)
        {
            if (!aborted)
            {
                error(file, line, 1, "script expands to more than " + std::to_string(kMaxLines) + " lines");
            }

            aborted = true;
            return;
        }

        const U16 t = Str::trimmed(text);
        if (!t.empty())
        {
            res.lines.push_back({ Str::u8(t), file, line, off });
        }
    }

    std::optional<std::string> loadInclude(const std::string& fromName, const U16& target16, std::string* resolved,
                                           std::string* err)
    {
        const std::string target = Str::u8(target16);

        if (opts.includeRoot.empty())
        {
            *err = "!include is not available here (no include root)";
            return std::nullopt;
        }

        const std::string path = IncludePath::clean(
            (IncludePath::isAbsolute(target) ? std::string() : IncludePath::folderOf(fromName) + "/") + target);
        const std::string root = IncludePath::clean(opts.includeRoot);

        if (opts.readFile)
        {
            if ((path + "/").rfind(root + "/", 0) != 0 && path.rfind(root + "/", 0) != 0)
            {
                *err = "include '" + target + "' is outside the include root";
                return std::nullopt;
            }

            *resolved = path;
            auto d = opts.readFile(path);

            if (!d)
            {
                *err = "cannot read include '" + target + "'";
            }

            return d;
        }

        const std::string canon = IncludePath::canonical(path);
        const std::string canonRoot = IncludePath::canonical(root);

        if (canon.empty())
        {
            *err = "cannot find include '" + target + "'";
            return std::nullopt;
        }

        if (canon.rfind(canonRoot + "/", 0) != 0)
        {
            *err = "include '" + target + "' is outside the include root";
            return std::nullopt;
        }

        auto data = base::Fs::readFile(canon, kMaxFileBytes);

        if (!data)
        {
            *err = "cannot read include '" + target + "' (missing or larger than 4 MiB)";
            return std::nullopt;
        }

        *resolved = canon;
        return data;
    }

    void processText(int file, const U16& text, int depth)
    {
        const std::vector<U16> physical = Str::lines(text);
        bool inBlock = false;
        U16 pending;
        int pendingLine = 0;
        int pendingOff = 0;

        for (std::size_t i = 0; i < physical.size() && !aborted; ++i)
        {
            U16View raw = physical[i];

            if (!raw.empty() && raw.back() == u'\r')
            {
                raw.remove_suffix(1);
            }

            if (raw.size() > kMaxLineChars)
            {
                error(file, int(i) + 1, 1, "line longer than " + std::to_string(kMaxLineChars) + " characters");
                continue;
            }

            const U16 stripped = Lexer::stripComments16(raw, &inBlock);

            if (pending.empty())
            {
                pendingLine = int(i) + 1;
                pendingOff = 0;

                while (std::size_t(pendingOff) < stripped.size() && Lexer::isSpace(stripped[std::size_t(pendingOff)]))
                {
                    ++pendingOff;
                }
            }

            if (Lexer::endsWithContinuation16(stripped))
            {
                U16 t = Str::trimmed(stripped);
                t.pop_back();
                pending += t + u' ';
                continue;
            }

            const U16 logical = pending + stripped;
            pending.clear();
            handleLine(file, pendingLine, pendingOff, logical, depth);
        }

        if (!pending.empty())
        {
            handleLine(file, pendingLine, pendingOff, pending, depth);
        }

        if (inBlock)
        {
            error(file, int(physical.size()), 1, u"unterminated /* comment");
        }
    }

    // Lines that only affect conditional state while skipping.
    static bool isConditional(const U16& first)
    {
        return first == u"!if" || first == u"!ifdef" || first == u"!ifndef" || first == u"!else" || first == u"!endif";
    }

    // Collects a !macro body; true when the line was taken.
    bool collect(const U16& t, int file, int ln)
    {
        if (!collecting)
        {
            return false;
        }

        if (Str::startsWith(t, u"!macroend"))
        {
            macros[Str::lower(macroName)] = macroDef;
            collecting = false;
        }
        else if (Str::startsWith(t, u"!macro "))
        {
            error(file, ln, 1, u"nested !macro is not supported");
        }
        else
        {
            macroDef.body.push_back({ t, file, ln });
        }

        return true;
    }

    void handleLine(int file, int ln, int off, const U16& logical, int depth)
    {
        const U16 t = Str::trimmed(logical);

        if (t.empty() || collect(t, file, ln))
        {
            return;
        }

        const U16 first = Str::lower(Str::firstWord(t));

        if (!active() && !isConditional(first))
        {
            return;
        }

        if (t[0] != u'!')
        {
            emitLine(substitute(t, file, ln), file, ln, off);
            return;
        }

        const bool literal = first == u"!ifdef" || first == u"!ifndef" || first == u"!undef" || first == u"!macro" ||
                             first == u"!else" || first == u"!endif";
        std::string tokErr;
        const std::vector<Lexer::Token16> toks = Lexer::tokenize16(literal ? t : substitute(t, file, ln), &tokErr);

        if (!tokErr.empty())
        {
            error(file, ln, 1, tokErr);
            return;
        }

        directive(file, ln, off, toks, depth);
    }

    using Toks = std::vector<Lexer::Token16>;

    static U16 arg(const Toks& toks, std::size_t i) { return i < toks.size() ? toks[i].text : U16(); }

    void directive(int file, int ln, int off, const Toks& toks, int depth)
    {
        const U16 cmd = Str::lower(toks[0].text);

        if (cmd == u"!define")
        {
            return define(file, ln, toks);
        }

        if (cmd == u"!undef")
        {
            defines.erase(arg(toks, 1));
            return;
        }

        if (cmd == u"!ifdef" || cmd == u"!ifndef")
        {
            const bool parent = active();
            const bool defined = defines.contains(arg(toks, 1));
            const bool cond = cmd == u"!ifdef" ? defined : !defined;
            conds.push_back({ parent, parent && cond, parent && cond, false, ln });
            return;
        }

        if (cmd == u"!if")
        {
            return ifLine(file, ln, toks);
        }

        if (cmd == u"!else")
        {
            return elseLine(file, ln);
        }

        if (cmd == u"!endif")
        {
            if (conds.empty())
            {
                error(file, ln, 1, u"!endif without !if");
                return;
            }

            conds.pop_back();
            return;
        }

        if (cmd == u"!include")
        {
            return include(file, ln, toks, depth);
        }

        if (cmd == u"!macro")
        {
            return beginMacro(file, ln, toks);
        }

        if (cmd == u"!macroend")
        {
            error(file, ln, 1, u"!macroend without !macro");
            return;
        }

        if (cmd == u"!insertmacro")
        {
            return insertMacro(file, ln, off, toks, depth);
        }

        if (cmd == u"!error")
        {
            error(file, ln, 1, arg(toks, 1));
            return;
        }

        if (cmd == u"!warning")
        {
            warn(file, ln, 1, arg(toks, 1));
            return;
        }

        error(file, ln, toks[0].col, u"unknown preprocessor directive '" + toks[0].text + u"'");
    }

    void define(int file, int ln, const Toks& toks)
    {
        if (toks.size() < 2)
        {
            error(file, ln, 1, u"!define needs a name");
            return;
        }

        const U16 name = arg(toks, 1);

        if (reserved().contains(name))
        {
            error(file, ln, toks[1].col, u"'" + name + u"' is a reserved constant name");
            return;
        }

        U16 val = toks.size() == 2 ? U16(u"1") : U16();

        for (std::size_t i = 2; i < toks.size(); ++i)
        {
            val += (i > 2 ? u" " : u"") + toks[i].text;
        }

        defines[name] = val;
    }

    void ifLine(int file, int ln, const Toks& toks)
    {
        const bool parent = active();
        bool cond = false;

        if (parent)
        {
            if (toks.size() == 4 && (arg(toks, 2) == u"==" || arg(toks, 2) == u"!="))
            {
                cond = (arg(toks, 1) == arg(toks, 3)) == (arg(toks, 2) == u"==");
            }
            else if (toks.size() == 2)
            {
                cond = !arg(toks, 1).empty() && arg(toks, 1) != u"0";
            }
            else
            {
                error(file, ln, 1, u"!if expects: !if value | !if a == b | !if a != b");
            }
        }

        conds.push_back({ parent, parent && cond, parent && cond, false, ln });
    }

    void elseLine(int file, int ln)
    {
        if (conds.empty() || conds.back().seenElse)
        {
            error(file, ln, 1, u"!else without !if");
            return;
        }

        CondFrame& f = conds.back();
        f.seenElse = true;
        f.active = f.parentActive && !f.taken;
        f.taken = f.taken || f.active;
    }

    void include(int file, int ln, const Toks& toks, int depth)
    {
        if (depth >= kMaxIncludeDepth)
        {
            error(file, ln, 1, "includes nested deeper than " + std::to_string(kMaxIncludeDepth));
            return;
        }

        if (toks.size() != 2)
        {
            error(file, ln, 1, u"!include expects one file name");
            return;
        }

        std::string resolved, err;
        const auto data = loadInclude(res.files[std::size_t(file)].name, arg(toks, 1), &resolved, &err);

        if (!data)
        {
            error(file, ln, toks[1].col, err);
            return;
        }

        for (int f = file; f >= 0; f = res.files[std::size_t(f)].parent)
        {
            if (res.files[std::size_t(f)].name == resolved)
            {
                error(file, ln, 1, "include cycle: " + resolved);
                return;
            }
        }

        const int idx = addFile(resolved, file, ln);
        processText(idx, decode(*data), depth + 1);
    }

    void beginMacro(int file, int ln, const Toks& toks)
    {
        if (toks.size() < 2)
        {
            error(file, ln, 1, u"!macro needs a name");
            return;
        }

        collecting = true;
        macroName = arg(toks, 1);
        macroDef = Macro();

        for (std::size_t i = 2; i < toks.size(); ++i)
        {
            macroDef.params.push_back(toks[i].text);
        }

        macroFile = file;
        macroLine = ln;
    }

    void insertMacro(int file, int ln, int off, const Toks& toks, int depth)
    {
        if (toks.size() < 2)
        {
            error(file, ln, 1, u"!insertmacro needs a macro name");
            return;
        }

        const auto it = macros.find(Str::lower(toks[1].text));

        if (it == macros.end())
        {
            error(file, ln, toks[1].col, u"undefined macro '" + toks[1].text + u"'");
            return;
        }

        const Macro m = it->second; // a copy: the body may (re)define macros

        if (toks.size() - 2 != m.params.size())
        {
            error(file, ln, 1,
                  u"macro '" + toks[1].text + u"' takes " + num(long(m.params.size())) + u" argument(s), got " +
                      num(long(toks.size()) - 2));
            return;
        }

        if (macroDepth >= kMaxMacroDepth)
        {
            error(file, ln, 1, "macros nested deeper than " + std::to_string(kMaxMacroDepth));
            return;
        }

        ++macroDepth;

        for (const auto& bl : m.body)
        {
            U16 text = bl.text;

            for (std::size_t p = 0; p < m.params.size(); ++p)
            {
                text = Str::replaceAll(text, u"${" + m.params[p] + u"}", toks[2 + p].text);
            }

            handleLine(bl.file, bl.line, off, text, depth);
        }

        --macroDepth;
    }
};

} // namespace

bool Preprocessor::isReservedConstant(const std::string& name)
{
    return reserved().contains(Text::toUtf16(name));
}

Diagnostic PreprocessResult::make(int file, int line, int col, Diagnostic::Severity sev, const std::string& msg) const
{
    Diagnostic d;
    d.severity = sev;
    const bool known = file >= 0 && std::size_t(file) < files.size();
    d.file = known ? files[std::size_t(file)].name : std::string();
    d.line = line;
    d.col = col;
    d.message = msg;

    if (known)
    {
        for (int f = file; files[std::size_t(f)].parent >= 0; f = files[std::size_t(f)].parent)
        {
            d.includedFrom.push_back(files[std::size_t(files[std::size_t(f)].parent)].name + ":" +
                                     std::to_string(files[std::size_t(f)].parentLine));
        }
    }

    return d;
}

PreprocessResult Preprocessor::run(const std::string& mainName, std::string_view mainSource,
                                   const PreprocessOptions& opts)
{
    PreprocessResult r;
    Processor p(opts, r);
    p.run(mainName, mainSource);
    return r;
}

} // namespace updraft::uds
