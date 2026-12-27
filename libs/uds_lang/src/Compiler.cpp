#include "updraft/uds/Compiler.h"
#include "CorpusRecorder.h"
#include "Payload.h"
#include "ScriptText.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Regex.h"
#include "updraft/base/Url.h"
#include "updraft/base/Version.h"
#include "updraft/uds/Lexer.h"
#include "updraft/uds/OpTable.h"
#include "updraft/uds/Preprocessor.h"
#include "updraft/uds/ScriptWords.h"
#include "updraft/uds/Strings.h"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <set>

namespace updraft::uds
{

namespace
{

using base::Json;
using T = ScriptText;
constexpr int kMaxInstructions = 1000000;
constexpr int kMaxNesting = 64;

struct Word
{
    std::string text;
    bool startsQuoted = false;
    int col = 1;
};

struct Line
{
    std::string text;
    int file = 0;
    int line = 0;
    int colOffset = 0;
};

using Words = std::vector<Word>;

Words tokenize(const std::string& line, std::string* error = nullptr)
{
    std::string why;
    Words out;

    for (const Token& t : Lexer::tokenize(line, &why))
    {
        out.push_back({ T::read(t.text), t.startsQuoted, t.col });
    }

    if (error && !why.empty())
    {
        *error = T::read(why);
    }

    return out;
}

// What a name may look like, and which are taken.
class Names
{
public:
    static bool builtin(const std::string& u) { return T::has(ScriptWords::builtinVariables(), u); }

    static bool readOnly(const std::string& u) { return T::has(ScriptWords::readOnlyVariables(), u); }

    static bool isRegister(const std::string& u) // $0..$9, $R0..$R9
    {
        return (u.size() == 1 && T::asciiDigit(u[0])) || (u.size() == 2 && u[0] == 'R' && T::asciiDigit(u[1]));
    }

    // [A-Z_][A-Z0-9_]*: a variable or LangString name once upper-cased
    static bool upperIdent(const std::string& u)
    {
        if (u.empty() || !(u[0] == '_' || (u[0] >= 'A' && u[0] <= 'Z')))
        {
            return false;
        }

        return std::all_of(u.begin(), u.end(),
                           [](char c)
                           {
                               return c == '_' || (c >= 'A' && c <= 'Z') || T::asciiDigit(c);
                           });
    }

    // A first character from `first`, the rest from `rest` (ASCII letters and digits, plus the extra characters given).
    static bool ascii(std::string_view s, bool firstDigit, std::string_view firstExtra, std::string_view restExtra)
    {
        if (s.empty())
        {
            return false;
        }

        const auto ok = [](char c, bool digit, std::string_view extra)
        {
            return T::asciiLetter(c) || (digit && T::asciiDigit(c)) || extra.find(c) != std::string_view::npos;
        };

        if (!ok(s[0], firstDigit, firstExtra))
        {
            return false;
        }

        return std::all_of(s.begin() + 1, s.end(),
                           [&](char c)
                           {
                               return ok(c, true, restExtra);
                           });
    }
};

// The script's fixed-shape values, as the regular expressions the compiler has always used.
class Patterns
{
public:
    static const base::Regex& get(const char* pattern)
    {
        static std::map<std::string, base::Regex> cache;
        auto it = cache.find(pattern);

        if (it == cache.end())
        {
            it = cache.emplace(pattern, *base::Regex::compile(pattern)).first;
        }

        return it->second;
    }

    static bool matches(const char* pattern, std::string_view s) { return get(pattern).matchesWhole(s); }
};

struct Cond
{
    Json json;
    std::optional<bool> constant;
};

Json object(std::initializer_list<std::pair<const char*, Json>> entries)
{
    Json::Object o;

    for (const auto& [k, v] : entries)
    {
        o[k] = v;
    }

    return Json(std::move(o));
}

Json constJson(bool v)
{
    return object({ { "k", "const" }, { "v", v } });
}

class Compiler
{
public:
    Compiler(const CompileOptions& o, PreprocessResult pp)
        : targetOs(o.target.os),
          payloadDir(T::read(o.payloadDir)),
          pp(std::move(pp))
    {
        prog.target = o.target.id();

        for (const SourceLine& l : this->pp.lines)
        {
            lines.push_back({ T::read(l.text), l.file, l.line, l.colOffset });
        }
    }

    CompileResult run()
    {
        diags.assign(pp.diagnostics.begin(), pp.diagnostics.end());

        for (const auto& f : pp.files)
        {
            prog.sources.push_back(T::read(f.name));
        }

        if (prog.sources.empty())
        {
            prog.sources.emplace_back();
        }

        prescan();

        for (const Line& l : lines)
        {
            if (stop)
            {
                break;
            }

            handle(l);
        }

        finish();
        CompileResult r;
        r.diagnostics = diags;

        if (!hasErrors(diags))
        {
            r.program = prog;
        }

        return r;
    }

private:
    const std::string targetOs;
    const std::string payloadDir;
    PreprocessResult pp;
    std::vector<Line> lines;
    Program prog;
    std::vector<Diagnostic> diags;
    bool stop = false;
    int instrCount = 0;

    // current block
    enum class BlockKind
    {
        None,
        Section,
        Function
    } blockKind = BlockKind::None;
    int blockLine = 0;
    int blockFile = 0;
    std::vector<Instr> cur;
    std::set<std::string> varSet; // prog.vars, for lookups
    SectionIR curSection;
    int curFunction = -1;
    std::map<std::string, int> labels;

    struct Fixup
    {
        int instr;
        int arg;
        std::string label;
        int line;
        int file;
        int col;
    };

    std::vector<Fixup> fixups;
    std::set<std::string> sectionIds;
    PageIR curPage; // the `Page custom` being filled by Field lines
    bool inCustomPage = false;
    bool pageSkipped = false; // Page.<os> custom for another OS: fields are parsed and dropped
    std::set<std::string> pageIds;

    struct ValidatorUse
    {
        std::string func, page;
        int file, line, col;
    };

    std::vector<ValidatorUse> validators; // checked in finish(): the function bodies must exist by then

    struct SectionUndoUse
    {
        std::string name;
        int file, line, col;
    };

    std::vector<SectionUndoUse> sectionUndoFns;
    std::string dirGeneric, dirSpecific;
    int activationFile = 0, activationLine = 0;

    struct Frame
    {
        enum Kind
        {
            If,
            While,
            ForEach
        } kind = If;

        bool parentLive = true, live = true, chainTaken = false, seenElse = false;
        int jf = -1;
        std::vector<int> endJumps;
        int loopTop = -1;
        std::string var;
        int line = 0;
    };

    std::vector<Frame> frames;

    // ---------- helpers ----------
    bool live() const { return frames.empty() ? true : frames.back().live; }

    int ip() const { return int(cur.size()); }

    bool otherOs(const std::string& suffixOs) const { return !suffixOs.empty() && suffixOs != targetOs; }

    Diagnostic make(int file, int line, int col, Diagnostic::Severity sev, const std::string& msg) const
    {
        return pp.make(file, line, col, sev, msg);
    }

    void diag(const Line& l, int col, const std::string& msg, Diagnostic::Severity sev = Diagnostic::Severity::Error)
    {
        diags.push_back(make(l.file, l.line, col + l.colOffset, sev, msg));
    }

    void err(const Line& l, const Word& t, const std::string& msg) { diag(l, t.col, msg); }

    void err(const Line& l, const std::string& msg) { diag(l, 1, msg); }

    void addVar(const std::string& u)
    {
        if (varSet.insert(u).second)
        {
            prog.vars.push_back(u);
        }
    }

    // $APPDIR needs a runtime that knows it, so any script that mentions it is format 3 (an older setup refuses it up front)
    mutable bool usesAppDir = false;

    bool varKnown(const std::string& u) const
    {
        if (u == "APPDIR")
        {
            usesAppDir = true;
        }

        return Names::builtin(u) || Names::isRegister(u) || varSet.count(u) > 0;
    }

    bool checkString(const Line& l, const Word& t, const std::string& s)
    {
        std::string e;

        if (Strings::validateInterpolation(
                s,
                [&](const std::string& n)
                {
                    return varKnown(n);
                },
                &e))
        {
            return true;
        }

        err(l, t, e);
        return false;
    }

    int put(Instr i, const Line& l)
    {
        if (!live())
        {
            return -1;
        }

        if (++instrCount > kMaxInstructions)
        {
            err(l, T::fmt("script compiles to more than %1 instructions", { T::num(kMaxInstructions) }));
            stop = true;
            return -1;
        }

        i.line = l.line;
        i.file = l.file;
        cur.push_back(std::move(i));
        return ip() - 1;
    }

    void patch(int idx, int target)
    {
        if (idx >= 0 && idx < ip())
        {
            cur[std::size_t(idx)].target = target;
        }
    }

    static Instr instr(const char* name, int target = -1)
    {
        Instr i;
        i.op = name;
        i.target = target;
        return i;
    }

    // ---------- pre-scan: function names and Var declarations ----------
    void prescan()
    {
        for (const Line& l : lines)
        {
            const Words t = tokenize(l.text);

            if (t.empty())
            {
                continue;
            }

            const std::string c = T::lower(t[0].text);
            if (c == "function" && t.size() >= 2)
            {
                declareFunction(l, t[1]);
            }
            else if (c == "langstring" && t.size() >= 2)
            {
                declareVar(l, t[1], "invalid LangString name '%1'");
            }
            else if (c == "var")
            {
                for (std::size_t i = 1; i < t.size(); ++i)
                {
                    if (!T::ieq(t[i].text, "/GLOBAL"))
                    {
                        declareVar(l, t[i], "invalid variable name '%1'");
                    }
                }
            }
        }
    }

    void declareFunction(const Line& l, const Word& n)
    {
        if (prog.functionIndex(n.text) >= 0)
        {
            err(l, n, T::fmt("function '%1' is defined twice", { n.text }));
        }
        else
        {
            prog.functions.push_back({ n.text, {} });
        }
    }

    void declareVar(const Line& l, const Word& w, const char* invalid)
    {
        const std::string u = T::upper(w.text);
        if (!Names::upperIdent(u))
        {
            err(l, w, T::fmt(invalid, { w.text }));
        }
        else if (Names::builtin(u) || Names::isRegister(u))
        {
            err(l, w, T::fmt("'%1' is a built-in variable", { w.text }));
        }
        else
        {
            addVar(u);
        }
    }

    // ---------- block management ----------
    void closeBlock(const Line* l)
    {
        if (!frames.empty())
        {
            const Frame& f = frames.back();
            diag(lines.empty() ? Line{} : (l ? *l : lines.back()), 1,
                 T::fmt("unclosed ${%1} (opened at line %2)",
                 {
                     f.kind == Frame::If      ? "If"
                     : f.kind == Frame::While ? "While"
                                              : "ForEach",
                     T::num(f.line)
                 }));
            frames.clear();
        }

        resolveLabels();

        if (blockKind == BlockKind::Section)
        {
            curSection.code = cur;
            prog.sections.push_back(curSection);
        }
        else if (blockKind == BlockKind::Function && curFunction >= 0)
        {
            prog.functions[std::size_t(curFunction)].code = cur;
        }

        blockKind = BlockKind::None;
        cur.clear();
        labels.clear();
        fixups.clear();
    }

    void resolveLabels()
    {
        for (const Fixup& f : fixups)
        {
            const auto it = labels.find(T::lower(f.label));

            if (it == labels.end())
            {
                diags.push_back(make(f.file, f.line, f.col, Diagnostic::Severity::Error,
                                     T::fmt("undefined label '%1'", { f.label })));
                continue;
            }

            Instr& in = cur[std::size_t(f.instr)];
            if (f.arg < 0)
            {
                in.target = it->second;
            }
            else
            {
                in.args[std::size_t(f.arg)] = T::num(it->second);
            }
        }
    }

    void finish()
    {
        if (usesAppDir)
        {
            prog.minFormat = std::max(prog.minFormat, 3);
        }

        for (const RequirementIR& r : prog.requirements)
        {
            if (r.kind == "memory")
            {
                prog.minFormat = std::max(prog.minFormat, 4);
            }
        }

        if (inCustomPage)
        {
            diags.push_back(make(lines.empty() ? 0 : lines.back().file, lines.empty() ? 0 : lines.back().line, 1,
                                 Diagnostic::Severity::Error,
                                 T::fmt("Page custom '%1' without PageEnd", { curPage.id })));
            inCustomPage = false;
        }

        if (blockKind != BlockKind::None)
        {
            diags.push_back(
                make(blockFile, blockLine, 1, Diagnostic::Severity::Error,
                     blockKind == BlockKind::Section ? "Section without SectionEnd" : "Function without FunctionEnd"));
            closeBlock(nullptr);
        }

        prog.installDir = dirSpecific.empty() ? dirGeneric : dirSpecific;

        for (const ValidatorUse& v : validators)
        {
            checkValidator(v);
        }

        for (const SectionUndoUse& u : sectionUndoFns)
        {
            checkSectionUndo(u);
        }

        checkActivation();
    }

    void checkSectionUndo(const SectionUndoUse& u)
    {
        const std::string id = u.name.substr(3);
        const bool found = std::any_of(prog.sections.begin(), prog.sections.end(),
                                       [&](const SectionIR& s)
                                       {
                                           return T::ieq(s.id, id) || (s.id.empty() && T::ieq(s.name, id));
                                       });
        if (!found)
        {
            diags.push_back(
                make(u.file, u.line, u.col, Diagnostic::Severity::Error,
                     T::fmt("unknown callback '%1' (un.<section id> needs a section with that id)", { u.name })));
        }
    }

    // ---------- Requires ----------
    // Requires os "windows>=10.0.19041" ["macos>=12"]...       any of them
    // Requires diskspace 500MB [/dir "$INSTDIR"]
    // Requires memory 4GB
    // Requires runtime NAME ["version"] [/installer "payload/path"] [/args "..."] [/detect "cmd"]
    // Requires command "name[>=version]" [/detect "cmd"]
    // Requires check Function                                 read-only, like a page's /validate
    void requiresDirective(const Line& l, const Words& t)
    {
        if (t.size() < 3)
        {
            err(l, "expected: Requires os|diskspace|memory|runtime|command|check ...");
            return;
        }

        RequirementIR r;
        r.kind = T::lower(t[1].text);
        r.file = l.file;
        r.line = l.line;
        std::vector<std::string> pos;

        if (!requiresFlags(l, t, &r, &pos))
        {
            return;
        }

        for (const std::string& p : pos)
        {
            if (Strings::hasVariables(p))
            {
                err(l, "Requires values must be literal");
                return;
            }
        }

        using Handler = bool (Compiler::*)(const Line&, const Words&, const std::vector<std::string>&, RequirementIR*);

        static const std::map<std::string, Handler> kinds =
        {
            {
                "os",
                &Compiler::requiresOs
            },
            {
                "diskspace",
                &Compiler::requiresDiskSpace
            },
            {
                "memory",
                &Compiler::requiresMemory
            },
            {
                "runtime",
                &Compiler::requiresRuntime
            },
            {
                "command",
                &Compiler::requiresCommand
            },
            {
                "check",
                &Compiler::requiresCheck
            }
        };

        const auto h = kinds.find(r.kind);

        if (h == kinds.end())
        {
            err(l, t[1],
                T::fmt("Requires: unknown kind '%1' (os, diskspace, memory, runtime, command, check)", { t[1].text }));
            return;
        }

        if ((this->*h->second)(l, t, pos, &r))
        {
            prog.requirements.push_back(r);
        }
    }

    bool requiresFlags(const Line& l, const Words& t, RequirementIR* r, std::vector<std::string>* pos)
    {
        for (std::size_t i = 2; i < t.size(); ++i)
        {
            if (t[i].startsQuoted || !t[i].text.starts_with('/'))
            {
                pos->push_back(t[i].text);
                continue;
            }

            const std::string fl = T::lower(t[i].text);

            if (i + 1 >= t.size())
            {
                err(l, t[i], T::fmt("%1 needs a value", { t[i].text }));
                return false;
            }

            const Word& v = t[++i];

            if (fl == "/dir" && r->kind == "diskspace")
            {
                r->dir = v.text;
            }
            else if (fl == "/installer" && r->kind == "runtime")
            {
                r->installer = v.text;
            }
            else if (fl == "/args" && r->kind == "runtime")
            {
                r->installerArgs = v.text;
            }
            else if (fl == "/detect" && (r->kind == "runtime" || r->kind == "command"))
            {
                r->detect = v.text;
            }
            else
            {
                err(l, t[i - 1], T::fmt("Requires %1 has no flag %2", { r->kind, t[i - 1].text }));
                return false;
            }

            if (fl != "/dir" && fl != "/args" && Strings::hasVariables(v.text))
            {
                err(l, v, T::fmt("Requires %1 must be literal", { fl }));
                return false;
            }
        }

        return true;
    }

    bool requiresOs(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r)
    {
        for (const std::string& p : pos)
        {
            if (!Patterns::matches("(?i)(windows|macos|linux)(>=(\\d+(\\.\\d+)*))?", p))
            {
                err(l,
                    T::fmt(
                        "Requires os takes \"windows\", \"macos\" or \"linux\", optionally with >=VERSION (got '%1')",
                        { p }));
                return false;
            }
        }

        r->args = pos;
        return true;
    }

    bool requiresDiskSpace(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r)
    {
        if (!requiredBytes(l, pos, r))
        {
            return false;
        }

        if (r->dir.empty())
        {
            r->dir = "$INSTDIR";
        }

        return true;
    }

    bool requiresMemory(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r)
    {
        return requiredBytes(l, pos, r);
    }

    bool requiredBytes(const Line& l, const std::vector<std::string>& pos, RequirementIR* r)
    {
        if (pos.size() != 1 || !Patterns::matches("(?i)(\\d+(?:\\.\\d+)?)\\s*(B|KB|MB|GB|TB)?", pos[0]))
        {
            err(l, T::fmt("Requires %1 takes one size such as 500MB", { r->kind }));
            return false;
        }

        const std::string& s = pos[0];
        const std::size_t numberEnd = s.find_first_not_of("0123456789.");
        const std::string number = s.substr(0, numberEnd);
        const std::size_t unitAt =
            numberEnd == std::string::npos ? s.size() : s.find_first_not_of(" \t\n\v\f\r", numberEnd);
        const std::string unit = T::upper(unitAt == std::string::npos ? std::string() : s.substr(unitAt));
        const double mult = unit == "TB" ? 1e12 : unit == "GB" ? 1e9 : unit == "MB" ? 1e6 : unit == "KB" ? 1e3 : 1;
        const double bytes = std::strtod(number.c_str(), nullptr) * mult; // saturates, as the conversion did on arm64
        r->args =
        {
            T::num(bytes >= 9223372036854775808.0 ? std::numeric_limits<std::int64_t>::max()
                                                  : std::int64_t(bytes))
        };
        return true;
    }

    bool requiresRuntime(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r)
    {
        static const std::vector<std::string> known =
        {
            "vcredist-x64", "vcredist-x86", "vcredist-arm64", "dotnet", "dotnet-desktop", "aspnetcore"
        };

        if (pos.empty() || pos.size() > 2)
        {
            err(l, "expected: Requires runtime NAME [\"version\"] [/installer FILE] [/args \"...\"] [/detect \"cmd\"]");
            return false;
        }

        if (pos.size() == 2 && !Patterns::matches("\\d+(\\.\\d+)*", pos[1]))
        {
            err(l, T::fmt("Requires runtime: '%1' is not a version", { pos[1] }));
            return false;
        }

        if (!T::has(known, T::lower(pos[0])) && r->detect.empty())
        {
            err(l, T::fmt("Requires runtime %1: unknown runtime; give /detect \"command\" (known: %2)",
                          { pos[0], base::Text::join(known, ", ") }));
            return false;
        }

        if (!r->installer.empty() && !payloadInstaller(l, r))
        {
            return false;
        }

        r->args = { T::lower(pos[0]) };

        if (pos.size() == 2)
        {
            r->args.push_back(pos[1]);
        }

        return true;
    }

    // Absolute here, as QDir judged it: '/', a Qt resource path (":x"), and on Windows a drive ("c:/x", "c:x"), which
    // a path joined onto the payload folder would replace.
    static bool outsidePayload(const std::string& clean)
    {
        if (clean.starts_with('/') || clean.starts_with(':') || clean.starts_with(".."))
        {
            return true;
        }

#ifdef _WIN32
        const std::u16string u = base::Text::toUtf16(clean);
        if (u.size() >= 2 && u[1] == u':')
        {
            return true;
        }
#endif

        return false;
    }

    bool payloadInstaller(const Line& l, RequirementIR* r)
    {
        const std::string clean = base::Fs::cleanPath(r->installer);

        if (outsidePayload(clean))
        {
            err(l, "/installer must be a file in the payload");
            return false;
        }

        if (!payloadDir.empty() && !PayloadDisk::isFile(payloadDir + '/' + clean))
        {
            err(l, T::fmt("/installer %1 is not in the payload", { r->installer }));
            return false;
        }

        r->installer = clean;
        return true;
    }

    bool requiresCommand(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r)
    {
        if (pos.size() != 1 || !Patterns::matches("([A-Za-z0-9_.+-]+)(>=(\\d+(\\.\\d+)*))?", pos[0]))
        {
            err(l, "Requires command takes one \"name\" or \"name>=version\"");
            return false;
        }

        const std::size_t ge = pos[0].find(">=");
        r->args = { pos[0].substr(0, ge) };

        if (ge != std::string::npos && ge + 2 < pos[0].size())
        {
            r->args.push_back(pos[0].substr(ge + 2));
        }

        return true;
    }

    bool requiresCheck(const Line& l, const Words& t, const std::vector<std::string>& pos, RequirementIR* r)
    {
        if (pos.size() != 1)
        {
            err(l, "expected: Requires check Function");
            return false;
        }

        r->args = pos;
        validators.push_back({ pos[0], "@requires", l.file, l.line, t[2].col + l.colOffset });
        return true;
    }

    // ---------- Activation ----------
    // Activation "url" /page id /key VAR [/out "A|B"] [/timeout s] [/offline allow|deny] [/deactivate auto|URL]
    // URLs are read with base::Url (ASCII, RFC 3986) and written back in its form.
    void activationDirective(const Line& l, const Words& t)
    {
        if (prog.activation.enabled())
        {
            err(l, "Activation is given twice");
            return;
        }

        ActivationIR a;
        std::vector<std::string> pos;

        if (!activationFlags(l, t, &a, &pos))
        {
            return;
        }

        if (pos.size() != 1)
        {
            err(l,
                "expected: Activation \"https://...\" /page ID /key VAR [/out \"A|B\"] [/timeout S] [/offline allow|deny] [/deactivate auto|URL]");
            return;
        }

        if (T::ieq(a.deactivateUrl, "auto") && !deactivateAuto(l, pos[0], &a))
        {
            return;
        }

        if (!a.deactivateUrl.empty() && !allowedUrl(a.deactivateUrl))
        {
            err(l, "/deactivate must be an https URL (http only for localhost)");
            return;
        }

        if (Strings::hasVariables(pos[0]))
        {
            err(l, t[1], "the activation URL must be literal");
            return;
        }

        const auto url = base::Url::parse(pos[0]);

        if (!url || !allowedUrl(pos[0]))
        {
            err(l, t[1], "the activation URL must be https:// (http only for localhost)");
            return;
        }

        if (a.page.empty() || a.keyVar.empty())
        {
            err(l, "Activation needs /page and /key");
            return;
        }

        for (const std::string& v : a.outVars)
        {
            if (!varSet.count(v))
            {
                err(l, T::fmt("Activation /out variable '%1' must be declared with Var", { v }));
                return;
            }
        }

        a.url = url->toString();
        prog.activation = a;
        activationFile = l.file;
        activationLine = l.line;
    }

    bool activationFlags(const Line& l, const Words& t, ActivationIR* a, std::vector<std::string>* pos)
    {
        for (std::size_t i = 1; i < t.size(); ++i)
        {
            if (t[i].startsQuoted || !t[i].text.starts_with('/'))
            {
                pos->push_back(t[i].text);
                continue;
            }

            const std::string fl = T::lower(t[i].text);

            if (i + 1 >= t.size())
            {
                err(l, t[i], T::fmt("%1 needs a value", { t[i].text }));
                return false;
            }

            const Word& v = t[++i];

            if (Strings::hasVariables(v.text))
            {
                err(l, v, T::fmt("Activation %1 must be literal", { fl }));
                return false;
            }

            const FlagResult r = activationFlag(l, fl, v, a);

            if (r == FlagResult::Unknown)
            {
                err(l, t[i - 1], T::fmt("unknown Activation flag '%1'", { t[i - 1].text }));
            }

            if (r != FlagResult::Ok)
            {
                return false;
            }
        }

        return true;
    }
    enum class FlagResult
    {
        Ok,
        Bad,
        Unknown
    }; // Bad: reported here; Unknown: reported by the caller

    FlagResult activationFlag(const Line& l, const std::string& fl, const Word& v, ActivationIR* a)
    {
        if (fl == "/page")
        {
            a->page = v.text;
        }
        else if (fl == "/key")
        {
            a->keyVar = T::upper(v.text);
        }
        else if (fl == "/out")
        {
            a->outVars = T::splitNonEmpty(T::upper(v.text), '|');
        }
        else if (fl == "/deactivate")
        {
            a->deactivateUrl = v.text; // "auto" is resolved once the URL is known
        }
        else if (fl == "/timeout")
        {
            std::int64_t n = 0;

            if (!base::Text::toInt64(v.text, &n) || n < 1 || n > 120)
            {
                err(l, v, "/timeout must be 1 to 120 seconds");
                return FlagResult::Bad;
            }

            a->timeoutSec = int(n);
        }
        else if (fl == "/offline")
        {
            if (!T::ieq(v.text, "allow") && !T::ieq(v.text, "deny"))
            {
                err(l, v, "/offline must be allow or deny");
                return FlagResult::Bad;
            }

            a->offlineAllowed = T::ieq(v.text, "allow");
        }
        else
        {
            return FlagResult::Unknown;
        }

        return FlagResult::Ok;
    }

    static bool allowedUrl(const std::string& text)
    {
        const auto u = base::Url::parse(text);

        if (!u || u->host().empty())
        {
            return false;
        }

        const bool local = u->host() == "localhost" || u->host() == "127.0.0.1";
        return u->scheme() == "https" || (u->scheme() == "http" && local);
    }

    // ".../v1/activate" -> ".../v1/deactivate", query and fragment kept
    bool deactivateAuto(const Line& l, const std::string& activateUrl, ActivationIR* a)
    {
        const auto u = base::Url::parse(activateUrl);

        if (!u || !u->path().ends_with("/activate"))
        {
            err(l, "/deactivate auto needs an activation URL ending in /activate; give the URL instead");
            return false;
        }

        const std::string text = u->toString();
        std::string tail = u->path();

        if (u->hasQuery())
        {
            tail += '?' + u->query();
        }

        if (u->hasFragment())
        {
            tail += '#' + u->fragment();
        }

        const std::string head = text.substr(0, text.size() - tail.size());
        a->deactivateUrl =
            head + u->path().substr(0, u->path().size() - 8) + "deactivate" + tail.substr(u->path().size());
        return true;
    }

    void checkActivation()
    {
        const ActivationIR& a = prog.activation;

        if (!a.enabled())
        {
            return;
        }

        auto fail = [&](const std::string& m)
        {
            diags.push_back(make(activationFile, activationLine, 1, Diagnostic::Severity::Error, m));
        };

        for (const PageIR& p : prog.pages)
        {
            if (p.type != "custom" || !T::ieq(p.id, a.page))
            {
                continue;
            }

            for (const FieldIR& f : p.fields)
            {
                if (f.var == a.keyVar)
                {
                    if (f.kind != "text")
                    {
                        fail(T::fmt("Activation /key %1 must be a text field", { a.keyVar }));
                    }
                    else if (!f.showIf.empty())
                    {
                        fail(T::fmt("Activation /key %1 cannot depend on /if", { a.keyVar }));
                    }
                    else if (T::has(a.outVars, a.keyVar))
                    {
                        fail("Activation /out cannot overwrite the key");
                    }

                    return;
                }
            }

            fail(T::fmt("Activation: page '%1' has no field %2", { a.page, a.keyVar }));
            return;
        }

        fail(T::fmt("Activation: no custom page '%1'", { a.page }));
    }

    // A validate function runs before anything is journaled, so it may only read and compare: no op that changes the
    // system (nothing could undo it), no MessageBox (the wizard calls it on the GUI thread), no Quit.
    void checkValidator(const ValidatorUse& v)
    {
        auto fail = [&](std::string msg)
        {
            if (v.page == "@requires")
            {
                msg = base::Text::replaceAll(msg, "page '@requires': validate function", "Requires check");
                msg = base::Text::replaceAll(msg, "page '@requires'", "Requires check");
                msg = base::Text::replaceAll(msg, "validate functions may", "check functions may");
            }

            diags.push_back(make(v.file, v.line, v.col, Diagnostic::Severity::Error, msg));
        };

        const int root = prog.functionIndex(v.func);

        if (root < 0)
        {
            fail(T::fmt("page '%1': undefined validate function '%2'", { v.page, v.func }));
            return;
        }

        if (prog.functions[std::size_t(root)].name.starts_with('.'))
        {
            fail(T::fmt("page '%1': a callback (%2) cannot be a validate function", { v.page, v.func }));
            return;
        }

        std::vector<int> todo{ root };
        std::set<int> seen{ root };
        while (!todo.empty())
        {
            const int f = todo.back();
            todo.pop_back();

            for (const Instr& in : prog.functions[std::size_t(f)].code)
            {
                if (in.op == "Call")
                {
                    if (in.target >= 0 && seen.insert(in.target).second)
                    {
                        todo.push_back(in.target);
                    }

                    continue;
                }

                if (in.op.starts_with("__") || in.op == "Return" || in.op == "Abort")
                {
                    continue;
                }

                const OpSpec* spec = OpTable::find(in.op);
                if (in.op == "Quit" || in.op == "MessageBox" || in.op == "RebootRequired" || !spec || spec->mutating)
                {
                    const std::string where = in.file >= 0 && in.file < int(prog.sources.size())
                                                  ? T::fileName(prog.sources[std::size_t(in.file)])
                                                  : std::string();
                    // the line number goes in as Qt's chained arg() put it: into the lowest %N left, which a name may hold
                    fail(T::qtArg(
                        T::fmt(
                            "page '%1': validate function '%2' uses %3 (%4:%5); validate functions may only read and compare",
                            { v.page, v.func, in.op, where }),
                        T::num(in.line)));
                    return;
                }
            }
        }
    }

    // ---------- command dispatch ----------
    void handle(const Line& l)
    {
        std::string terr;
        const Words toks = tokenize(l.text, &terr);

        if (!terr.empty())
        {
            err(l, terr);
            return;
        }

        if (toks.empty())
        {
            return;
        }

        if (toks[0].text.starts_with("${"))
        {
            handleLogic(l, toks);
            return;
        }

        handleCommand(l, toks);
    }

    // "name:" alone on a line
    bool labelDefinition(const Line& l, const Words& toks)
    {
        const std::string& cmd = toks[0].text;

        if (toks.size() != 1 || cmd.size() < 2 || cmd.back() != ':')
        {
            return false;
        }

        const std::string name = cmd.substr(0, cmd.size() - 1);

        if (!Names::ascii(name, false, "_", "_"))
        {
            return false;
        }

        if (blockKind == BlockKind::None)
        {
            err(l, toks[0], "label outside Section/Function");
            return true;
        }

        if (!live())
        {
            return true;
        }

        const std::string n = base::Text::lower(name);

        if (labels.count(n))
        {
            err(l, toks[0], T::fmt("label '%1' defined twice", { name }));
            return true;
        }

        labels[n] = ip();
        return true;
    }

    // "Cmd.windows" -> "Cmd" for windows; the suffix compares ignoring case and is counted in UTF-16 units
    static std::string platformSuffix(std::string* cmd)
    {
        std::string suffixOs;

        for (const char* os : { "windows", "macos", "linux", "haiku" })
        {
            const std::string suf = std::string(".") + os;
            const std::u16string u = base::Text::toUtf16(*cmd);

            if (u.size() <= suf.size() || !T::ieq(base::Text::fromUtf16(u.substr(u.size() - suf.size())), suf))
            {
                continue;
            }

            suffixOs = os;
            *cmd = base::Text::fromUtf16(u.substr(0, u.size() - suf.size()));
        }

        return suffixOs;
    }

    void handleCommand(const Line& l, const Words& toks)
    {
        if (labelDefinition(l, toks))
        {
            return;
        }

        std::string cmd = toks[0].text;
        const std::string suffixOs = platformSuffix(&cmd);
        const std::string lc = T::lower(cmd);

        // header and structure
        if (lc == "section")
        {
            return beginSection(l, toks);
        }

        if (lc == "sectionend")
        {
            return endSection(l);
        }

        if (lc == "function")
        {
            return beginFunction(l, toks);
        }

        if (lc == "functionend")
        {
            return endFunction(l);
        }

        if (blockKind == BlockKind::None)
        {
            return header(l, toks, lc, suffixOs);
        }

        if (otherOs(suffixOs))
        {
            validateOnly(l, toks, lc);
            return;
        }

        if (controlCommand(l, toks, cmd, lc))
        {
            return;
        }

        if (lc == "file")
        {
            compileFileOp(l, toks);
            return;
        }

        if (OpTable::isControl(lc))
        {
            err(l, toks[0], T::fmt("'%1' is only allowed outside Section/Function", { cmd }));
            return;
        }

        compileOp(l, toks, lc, true);
    }

    // Goto, Call, Return, Quit, Abort
    bool controlCommand(const Line& l, const Words& toks, const std::string& cmd, const std::string& lc)
    {
        if (lc == "goto")
        {
            if (toks.size() != 2)
            {
                err(l, "Goto expects one label");
                return true;
            }

            const int idx = put(instr("__jmp"), l);
            if (idx >= 0)
            {
                fixups.push_back({ idx, -1, toks[1].text, l.line, l.file, toks[1].col + l.colOffset });
            }
        }
        else if (lc == "call")
        {
            if (toks.size() != 2)
            {
                err(l, "Call expects one function name");
                return true;
            }

            const int f = prog.functionIndex(toks[1].text);

            if (f < 0)
            {
                err(l, toks[1], T::fmt("undefined function '%1'", { toks[1].text }));
                return true;
            }

            put(instr("Call", f), l);
        }
        else if (lc == "return" || lc == "quit")
        {
            if (toks.size() != 1)
            {
                err(l, T::fmt("%1 takes no arguments", { cmd }));
                return true;
            }

            put(instr(lc == "return" ? "Return" : "Quit"), l);
        }
        else if (lc == "abort")
        {
            if (toks.size() > 2)
            {
                err(l, "Abort takes at most one message");
                return true;
            }

            Instr i = instr("Abort");

            if (toks.size() == 2 && checkString(l, toks[1], toks[1].text))
            {
                i.args.push_back(toks[1].text);
            }

            put(i, l);
        }
        else
        {
            return false;
        }

        return true;
    }

    void validateOnly(const Line& l, const Words& toks, const std::string& lc)
    {
        if (lc == "goto" || lc == "call" || lc == "return" || lc == "quit" || lc == "abort")
        {
            return;
        }

        if (lc == "file")
        {
            compileFileOp(l, toks, true);
            return;
        }

        compileOp(l, toks, lc, false);
    }

    // ---------- header ----------
    using HeaderHandler = void (Compiler::*)(const Line&, Words&, const std::string& lc, const std::string& suffixOs);

    void header(const Line& l, Words t, const std::string& lc, const std::string& suffixOs)
    {
        static const std::map<std::string, HeaderHandler> handlers =
        {
            {
                "product",
                &Compiler::headerProduct
            },
            {
                "name",
                &Compiler::headerName
            },
            {
                "version",
                &Compiler::headerVersion
            },
            {
                "installdir",
                &Compiler::headerInstallDir
            },
            {
                "requestexecutionlevel",
                &Compiler::headerExecLevel
            },
            {
                "wizardicon",
                &Compiler::headerWizardArt
            },
            {
                "wizardimage",
                &Compiler::headerWizardArt
            },
            {
                "macbundleid",
                &Compiler::headerBundleId
            },
            {
                "wizardcolor",
                &Compiler::headerColor
            },
            {
                "activation",
                &Compiler::headerActivation
            },
            {
                "requires",
                &Compiler::headerRequires
            },
            {
                "var",
                &Compiler::headerVar
            },
            {
                "langstring",
                &Compiler::headerLangString
            },
            {
                "pageend",
                &Compiler::headerPageEnd
            },
            {
                "field",
                &Compiler::headerField
            },
            {
                "page",
                &Compiler::headerPage
            }
        };

        if (const auto h = handlers.find(lc); h != handlers.end())
        {
            (this->*h->second)(l, t, lc, suffixOs);
            return;
        }

        if (OpTable::find(lc) || lc == "goto" || lc == "call" || lc == "return" || lc == "abort" || lc == "quit" ||
            lc == "file")
        {
            err(l, t[0], T::fmt("command '%1' must be inside a Section or Function", { t[0].text }));
        }
        else
        {
            err(l, t[0], T::fmt("unknown command '%1'", { t[0].text }));
        }
    }

    bool need(const Line& l, const Words& t, std::size_t n)
    {
        if (t.size() == n + 1)
        {
            return true;
        }

        err(l, T::fmt("%1 expects %2 argument(s)", { t[0].text, T::num(std::int64_t(n)) }));
        return false;
    }

    void headerProduct(const Line& l, Words& t, const std::string&, const std::string&)
    {
        if (!need(l, t, 1))
        {
            return;
        }

        if (!Names::ascii(t[1].text, true, "", "._-"))
        {
            err(l, t[1], T::fmt("invalid product id '%1'", { t[1].text }));
            return;
        }

        prog.product = t[1].text;
    }

    void headerName(const Line& l, Words& t, const std::string&, const std::string&)
    {
        if (need(l, t, 1))
        {
            prog.name = t[1].text;
        }
    }

    void headerVersion(const Line& l, Words& t, const std::string&, const std::string&)
    {
        if (!need(l, t, 1))
        {
            return;
        }

        if (!base::Version::parse(t[1].text))
        {
            err(l, t[1], T::fmt("'%1' is not a valid semantic version", { t[1].text }));
            return;
        }

        prog.version = t[1].text;
    }

    void headerInstallDir(const Line& l, Words& t, const std::string&, const std::string& suffixOs)
    {
        if (!need(l, t, 1) || !checkString(l, t[1], t[1].text))
        {
            return;
        }

        if (suffixOs.empty())
        {
            dirGeneric = t[1].text;
        }
        else if (suffixOs == targetOs)
        {
            dirSpecific = t[1].text;
        }
    }

    void headerExecLevel(const Line& l, Words& t, const std::string&, const std::string&)
    {
        if (!need(l, t, 1))
        {
            return;
        }

        const std::string v = T::lower(t[1].text);

        if (v != "admin" && v != "user")
        {
            err(l, t[1], "RequestExecutionLevel must be 'admin' or 'user'");
            return;
        }

        prog.execLevel = v;
    }

    // WizardIcon|WizardImage "path/in/payload.png": the publisher's art for the setup wizard
    void headerWizardArt(const Line& l, Words& t, const std::string& lc, const std::string& suffixOs)
    {
        if (!need(l, t, 1))
        {
            return;
        }

        if (Strings::hasVariables(t[1].text))
        {
            err(l, t[1], T::fmt("%1 must be a literal path", { t[0].text }));
            return;
        }

        bool ok = false;
        const std::string rel = cleanRel(Strings::unescapeLiteral(t[1].text).value_or(t[1].text), &ok);

        if (!ok)
        {
            err(l, t[1],
                T::fmt("%1 '%2' must be relative to the payload and stay inside it", { t[0].text, t[1].text }));
            return;
        }

        if (!T::has({ "png", "jpg", "jpeg", "bmp" }, T::lower(T::suffix(rel))))
        {
            err(l, t[1], T::fmt("%1 must be a .png, .jpg or .bmp image", { t[0].text }));
            return;
        }

        if (!payloadDir.empty())
        { // with a payload at hand, the file must be in it
            const std::string root = PayloadDisk::canonical(payloadDir);
            const std::string canon =
                rel.starts_with(':') ? std::string() : PayloadDisk::canonical(payloadDir + '/' + rel);
            if (root.empty() || !canon.starts_with(root + '/') || !PayloadDisk::isFile(canon))
            {
                err(l, t[1], T::fmt("%1 '%2' is not a file in the payload", { t[0].text, rel }));
                return;
            }
        }

        if (otherOs(suffixOs))
        {
            return;
        }

        (lc == "wizardicon" ? prog.wizardIcon : prog.wizardImage) = rel;
    }

    // MacBundleId "com.acme.studio": what `updraftctl macapp` names the setup app (reverse DNS)
    void headerBundleId(const Line& l, Words& t, const std::string&, const std::string&)
    {
        if (!need(l, t, 1))
        {
            return;
        }

        if (!Patterns::matches("[A-Za-z0-9-]+(\\.[A-Za-z0-9-]+)+", t[1].text))
        {
            err(l, t[1], "MacBundleId must be reverse DNS like \"com.acme.studio\"");
            return;
        }

        prog.macBundleId = t[1].text;
    }

    // WizardColor "#RRGGBB": the accent for buttons, progress and the default art
    void headerColor(const Line& l, Words& t, const std::string&, const std::string& suffixOs)
    {
        if (!need(l, t, 1))
        {
            return;
        }

        if (!Patterns::matches("#[0-9A-Fa-f]{6}", t[1].text))
        {
            err(l, t[1], "WizardColor must be a colour like \"#0F766E\"");
            return;
        }

        if (otherOs(suffixOs))
        {
            return;
        }

        prog.wizardColor = T::upper(t[1].text);
    }

    void headerActivation(const Line& l, Words& t, const std::string&, const std::string&)
    {
        activationDirective(l, t);
    }

    void headerRequires(const Line& l, Words& t, const std::string&, const std::string&) { requiresDirective(l, t); }

    void headerVar(const Line&, Words&, const std::string&, const std::string&) {} // declared during prescan

    // LangString NAME lang "text" [lang "text"]...   (the name was declared as a variable by the prescan)
    void headerLangString(const Line& l, Words& t, const std::string&, const std::string&)
    {
        if (t.size() < 4 || t.size() % 2 != 0)
        {
            err(l, "expected: LangString NAME lang \"text\" [lang \"text\"]...");
            return;
        }

        const std::string name = T::upper(t[1].text);

        if (prog.langStrings.count(name))
        {
            err(l, t[1], T::fmt("LangString '%1' is defined twice", { t[1].text }));
            return;
        }

        std::map<std::string, std::string> per;

        for (std::size_t i = 2; i + 1 < t.size(); i += 2)
        {
            const std::string lang = T::lower(t[i].text);

            if (!Patterns::matches("[a-z]{2,3}(-[A-Za-z0-9]{2,8})?", lang))
            {
                err(l, t[i], T::fmt("'%1' is not a language code (use e.g. en, de, pt-BR)", { t[i].text }));
                return;
            }

            if (per.count(lang))
            {
                err(l, t[i], T::fmt("language '%1' given twice for %2", { lang, t[1].text }));
                return;
            }

            if (Strings::hasVariables(t[i + 1].text))
            {
                err(l, t[i + 1], "LangString texts cannot reference variables");
                return;
            }

            const auto text = Strings::unescapeLiteral(t[i + 1].text);

            if (!text)
            {
                err(l, t[i + 1], "invalid escape in LangString text");
                return;
            }

            per[lang] = *text;
        }

        prog.langStrings[name] = per;
    }

    void headerPageEnd(const Line& l, Words&, const std::string&, const std::string&)
    {
        if (!inCustomPage)
        {
            err(l, "PageEnd without Page custom");
            return;
        }

        if (!pageSkipped)
        {
            if (curPage.fields.empty())
            {
                err(l, T::fmt("Page custom '%1' has no Field", { curPage.id }));
            }
            else
            {
                prog.pages.push_back(curPage);
            }
        }

        inCustomPage = false;
    }

    void headerField(const Line& l, Words& t, const std::string&, const std::string&)
    {
        if (!inCustomPage)
        {
            err(l, "Field is only allowed between 'Page custom' and 'PageEnd'");
            return;
        }

        customField(l, t);
    }

    void headerPage(const Line& l, Words& t, const std::string&, const std::string& suffixOs)
    {
        if (inCustomPage)
        {
            err(l, "Page inside a custom page (missing PageEnd?)");
            return;
        }

        if (t.size() < 2)
        {
            err(l, "Page needs a type");
            return;
        }

        const std::string type = T::lower(t[1].text);

        if (!T::has(ScriptWords::pageTypes(), type))
        {
            err(l, t[1], T::fmt("unknown page type '%1'", { t[1].text }));
            return;
        }

        if (type == "custom")
        {
            beginCustomPage(l, t, suffixOs);
            return;
        }

        if (otherOs(suffixOs))
        {
            return;
        }

        PageIR p;
        p.type = type;

        for (std::size_t i = 2; i < t.size(); ++i)
        {
            if (!checkString(l, t[i], t[i].text))
            {
                return;
            }

            p.args.push_back(t[i].text);
        }

        prog.pages.push_back(p);
    }

    // Page custom "id" ["Title"] [/validate Function]
    void beginCustomPage(const Line& l, Words& t, const std::string& suffixOs)
    {
        std::string validate;
        Word validateTok;

        if (!t[t.size() - 2].startsQuoted && T::ieq(t[t.size() - 2].text, "/validate"))
        {
            validateTok = t.back();
            validate = validateTok.text;
            t.pop_back();
            t.pop_back();
        }

        for (std::size_t i = 2; i < t.size(); ++i)
        {
            if (!t[i].startsQuoted && t[i].text.starts_with('/'))
            {
                err(l, t[i],
                    T::fmt("unknown or incomplete Page flag '%1' (expected /validate Function)", { t[i].text }));
                return;
            }
        }

        if (t.size() < 3 || t.size() > 4)
        {
            err(l, "expected: Page custom \"id\" [\"Title\"] [/validate Function]");
            return;
        }

        if (!Names::ascii(t[2].text, false, "", "_.-"))
        {
            err(l, t[2], T::fmt("invalid page id '%1'", { t[2].text }));
            return;
        }

        if (!checkString(l, t[2], t[2].text))
        {
            return;
        }

        if (t.size() == 4 && !checkString(l, t[3], t[3].text))
        {
            return;
        }

        inCustomPage = true;
        pageSkipped = otherOs(suffixOs);
        curPage = PageIR();
        curPage.type = "custom";
        curPage.id = t[2].text;
        curPage.title = t.size() == 4 ? t[3].text : t[2].text;
        curPage.validate = validate;

        if (pageSkipped)
        {
            return;
        }

        if (!validate.empty())
        {
            validators.push_back({ validate, curPage.id, l.file, l.line, validateTok.col + l.colOffset });
        }

        if (!pageIds.insert(T::lower(curPage.id)).second)
        {
            err(l, t[2], T::fmt("duplicate page id '%1'", { curPage.id }));
        }
    }

    // Field <kind> VAR "label" ["default"] [/required] [/pattern "re"] [/options "a|b|c"] [/if CHECKVAR]
    void customField(const Line& l, const Words& t)
    {
        if (pageSkipped)
        {
            return;
        }

        FieldIR f;
        Words pos;

        if (!fieldFlags(l, t, &f, &pos))
        {
            return;
        }

        if (pos.size() < 3 || pos.size() > 4)
        {
            err(l, "expected: Field <text|check|dir|combo|radio> VAR \"label\" [\"default\"] [flags]");
            return;
        }

        f.kind = T::lower(pos[0].text);

        if (!T::has(ScriptWords::fieldKinds(), f.kind))
        {
            err(l, pos[0], T::fmt("unknown field kind '%1'", { pos[0].text }));
            return;
        }

        f.var = T::upper(pos[1].text);

        if (!varSet.count(f.var))
        {
            err(l, pos[1], T::fmt("field variable '%1' must be declared with Var", { pos[1].text }));
            return;
        }

        for (const FieldIR& o : curPage.fields)
        {
            if (o.var == f.var)
            {
                err(l, pos[1], T::fmt("variable '%1' is bound by two fields of this page", { pos[1].text }));
                return;
            }
        }

        f.label = pos[2].text;

        if (pos.size() == 4)
        {
            f.def = pos[3].text;
        }

        if (!checkString(l, pos[2], f.label))
        {
            return;
        }

        if (pos.size() == 4 && !checkString(l, pos[3], f.def))
        {
            return;
        }

        const bool choice = f.kind == "combo" || f.kind == "radio";

        if (choice && f.options.size() < 2)
        {
            err(l, T::fmt("%1 fields need /options \"a|b|...\" with at least two choices", { f.kind }));
            return;
        }

        if (!choice && !f.options.empty())
        {
            err(l, "/options only applies to combo and radio fields");
            return;
        }

        if (f.kind == "check" && !f.pattern.empty())
        {
            err(l, "/pattern does not apply to check fields");
            return;
        }

        if (choice && f.def.empty())
        {
            f.def = f.options.front();
        }

        if (choice && !T::has(f.options, f.def))
        {
            err(l, pos.back(), T::fmt("default '%1' is not one of the options", { f.def }));
            return;
        }

        curPage.fields.push_back(f);
    }

    bool fieldFlags(const Line& l, const Words& t, FieldIR* f, Words* pos)
    {
        for (std::size_t i = 1; i < t.size(); ++i)
        {
            if (t[i].startsQuoted || !t[i].text.starts_with('/'))
            {
                pos->push_back(t[i]);
                continue;
            }

            const std::string fl = T::lower(t[i].text);
            const bool hasValue = i + 1 < t.size();
            if (fl == "/required")
            {
                f->required = true;
            }
            else if (fl == "/if" && hasValue)
            {
                // shown only while a checkbox above it on this page is ticked
                const Word& v = t[++i];
                const std::string ctl = T::upper(v.text);

                const auto it = std::find_if(curPage.fields.begin(), curPage.fields.end(),
                                             [&](const FieldIR& o)
                                             {
                                                 return o.var == ctl;
                                             });
                if (it == curPage.fields.end() || it->kind != "check")
                {
                    err(l, v, T::fmt("/if needs a check field earlier on this page, not '%1'", { v.text }));
                    return false;
                }

                f->showIf = ctl;
            }
            else if ((fl == "/pattern" || fl == "/options") && hasValue)
            {
                const Word& v = t[++i];

                if (!checkString(l, v, v.text))
                {
                    return false;
                }

                if (fl == "/options")
                {
                    f->options = T::splitNonEmpty(v.text, '|');
                }
                else if (!base::Regex::compile(v.text))
                {
                    err(l, v, T::fmt("invalid regular expression '%1'", { v.text }));
                    return false;
                }
                else
                {
                    f->pattern = v.text;
                }
            }
            else
            {
                err(l, t[i], T::fmt("unknown or incomplete Field flag '%1'", { t[i].text }));
                return false;
            }
        }

        return true;
    }

    // ---------- sections and functions ----------
    void beginSection(const Line& l, const Words& t)
    {
        if (blockKind != BlockKind::None)
        {
            err(l, "Section inside another Section/Function");
            return;
        }

        curSection = SectionIR();
        std::vector<std::string> positional;

        for (std::size_t i = 1; i < t.size(); ++i)
        {
            if (t[i].startsQuoted || !t[i].text.starts_with('/'))
            {
                positional.push_back(t[i].text);
                continue;
            }

            const std::string f = T::lower(t[i].text);
            if (f == "/o")
            {
                curSection.optional = true;
            }
            else if (f == "/required")
            {
                curSection.required = true;
            }
            else
            {
                err(l, t[i], T::fmt("unknown Section flag '%1'", { t[i].text }));
            }
        }

        if (positional.empty() || positional.size() > 2)
        {
            err(l, "Section expects: Section \"Name\" [ID] [/o] [/required]");
        }

        if (curSection.optional && curSection.required)
        {
            err(l, "a Section cannot be both /o and /required");
        }

        if (!positional.empty())
        {
            curSection.name = positional[0];
        }

        if (positional.size() == 2)
        {
            curSection.id = positional[1];

            if (!sectionIds.insert(T::upper(curSection.id)).second)
            {
                err(l, T::fmt("duplicate section id '%1'", { curSection.id }));
            }
        }

        openBlock(BlockKind::Section, l);
    }

    void endSection(const Line& l)
    {
        if (blockKind != BlockKind::Section)
        {
            err(l, "SectionEnd without Section");
            return;
        }

        closeBlock(&l);
    }

    void beginFunction(const Line& l, const Words& t)
    {
        if (blockKind != BlockKind::None)
        {
            err(l, "Function inside another Section/Function");
            return;
        }

        if (t.size() != 2)
        {
            err(l, "Function expects a name");
            return;
        }

        const std::string& n = t[1].text;

        if (!Names::ascii(n, false, "_.", "_."))
        {
            err(l, t[1], T::fmt("invalid function name '%1'", { n }));
        }

        const bool undo =
            n.size() >= 3 && (n[0] | 0x20) == 'u' && (n[1] | 0x20) == 'n' && n[2] == '.'; // "un." in any case
        if ((n.starts_with('.') || undo) && !T::hasIgnoreCase(ScriptWords::callbacks(), n))
        {
            // un.<section id>: runs when Modify removes that section (checked in finish(), sections may come later)
            if (undo && n.size() > 3)
            {
                sectionUndoFns.push_back({ n, l.file, l.line, t[1].col + l.colOffset });
            }
            else
            {
                err(l, t[1], T::fmt("unknown callback '%1'", { n }));
            }
        }

        curFunction = prog.functionIndex(n);
        openBlock(BlockKind::Function, l);
    }

    void endFunction(const Line& l)
    {
        if (blockKind != BlockKind::Function)
        {
            err(l, "FunctionEnd without Function");
            return;
        }

        closeBlock(&l);
    }

    void openBlock(BlockKind kind, const Line& l)
    {
        blockKind = kind;
        blockLine = l.line;
        blockFile = l.file;
        cur.clear();
    }

    // ---------- ordinary ops ----------
    struct Parsed
    {
        Words pos;
        std::map<std::string, std::vector<std::string>> flags;
        bool nofail = false;
        bool ok = true;
    };

    // "/name" or "/name=value" (name: a letter, then letters, digits, '_' and '-')
    static bool flagWord(const std::string& s, std::string* name, std::optional<std::string>* value)
    {
        if (s.size() < 2 || s[0] != '/' || !T::asciiLetter(s[1]))
        {
            return false;
        }

        std::size_t i = 2;

        while (i < s.size() && (T::asciiLetter(s[i]) || T::asciiDigit(s[i]) || s[i] == '_' || s[i] == '-'))
        {
            ++i;
        }

        if (i < s.size() && s[i] != '=')
        {
            return false;
        }

        *name = base::Text::lower(s.substr(1, i - 1));
        *value = i < s.size() ? std::optional<std::string>(s.substr(i + 1)) : std::nullopt;
        return true;
    }

    Parsed splitArgs(const Line& l, const Words& t, const OpSpec& spec)
    {
        Parsed p;

        for (std::size_t i = 1; i < t.size(); ++i)
        {
            std::string name;
            std::optional<std::string> value;
            if (!t[i].startsQuoted && flagWord(t[i].text, &name, &value))
            {
                if (name == "nofail")
                {
                    p.nofail = true;
                    continue;
                }

                if (const auto f = spec.flags.find(name); f != spec.flags.end())
                {
                    if (value)
                    {
                        p.flags[name].push_back(*value);
                    }
                    else if (f->second != 1)
                    {
                        p.flags[name].push_back("1");
                    }
                    else if (i + 1 >= t.size())
                    {
                        err(l, t[i], T::fmt("flag /%1 needs a value", { name }));
                        p.ok = false;
                        break;
                    }
                    else
                    {
                        p.flags[name].push_back(t[++i].text);
                    }

                    continue;
                }
            }

            p.pos.push_back(t[i]);
        }

        return p;
    }

    std::string arityText(const OpSpec& spec) const
    {
        if (spec.maxArgs < 0)
        {
            return T::fmt("at least %1", { T::num(spec.minArgs) });
        }

        if (spec.minArgs == spec.maxArgs)
        {
            return T::num(spec.minArgs);
        }

        return T::fmt("%1-%2", { T::num(spec.minArgs), T::num(spec.maxArgs) });
    }

    void compileOp(const Line& l, const Words& toks, const std::string& lc, bool liveCmd)
    {
        const OpSpec* spec = OpTable::find(lc);

        if (!spec)
        {
            err(l, toks[0], T::fmt("unknown command '%1'", { toks[0].text }));
            return;
        }

        if (liveCmd && live() && !spec->runsOn(targetOs))
        {
            err(l, toks[0], T::fmt("'%1' is not supported on %2", { spec->name, targetOs }));
            return;
        }

        Parsed p = splitArgs(l, toks, *spec);

        if (!p.ok)
        {
            return;
        }

        const int n = int(p.pos.size());

        if (n < spec->minArgs || (spec->maxArgs >= 0 && n > spec->maxArgs))
        {
            err(l, toks[0], T::fmt("%1 expects %2 argument(s), got %3", { spec->name, arityText(*spec), T::num(n) }));
            return;
        }

        if (spec->requiresSD && !p.flags.count("sd"))
        {
            err(l, toks[0], T::fmt("%1 requires /SD <default> (unattended installs cannot answer it)", { spec->name }));
            return;
        }

        Instr in;
        in.op = spec->name;
        in.nofail = p.nofail;
        in.flags = p.flags;
        bool ok = true;

        for (int i = 0; i < n; ++i)
        {
            ok = opArgument(l, *spec, i, p.pos[std::size_t(i)], &in) && ok;
        }

        for (const auto& [name, values] : p.flags)
        {
            for (const std::string& v : values)
            {
                if (v != "1")
                {
                    ok = checkString(l, toks[0], v) && ok;
                }
            }
        }

        if (spec->name == "MessageBox")
        {
            ok = validateMessageBox(l, toks[0], in) && ok;
        }

        if (!ok || !liveCmd || !live())
        {
            return;
        }

        const int idx = put(in, l);

        if (idx < 0)
        {
            return;
        }

        for (int pos : spec->labels)
        {
            if (pos < int(in.args.size()) && !in.args[std::size_t(pos)].empty())
            {
                fixups.push_back({ idx, pos, in.args[std::size_t(pos)], l.line, l.file, toks[0].col + l.colOffset });
            }
        }
    }

    bool opArgument(const Line& l, const OpSpec& spec, int i, const Word& t, Instr* in)
    {
        if (spec.isOutVar(i))
        {
            if (!t.text.starts_with('$'))
            {
                err(l, t, T::fmt("argument %1 must be a variable (e.g. $0)", { T::num(i + 1) }));
                return false;
            }

            const std::string u = T::upper(t.text.substr(1));

            if (!varKnown(u))
            {
                err(l, t, T::fmt("undefined variable $%1", { u }));
                return false;
            }

            if (Names::readOnly(u))
            {
                err(l, t, T::fmt("$%1 is read-only", { u }));
                return false;
            }

            in->args.push_back(u);
            return true;
        }

        in->args.push_back(t.text); // a label is patched once the block closes
        return spec.isLabel(i) || checkString(l, t, t.text);
    }

    bool validateMessageBox(const Line& l, const Word& t, const Instr& in)
    {
        static const std::set<std::string> ids =
        {
            "IDOK", "IDCANCEL", "IDYES", "IDNO", "IDRETRY", "IDABORT", "IDIGNORE"
        };

        bool ok = true;

        if (!Patterns::matches(
                "MB_(OK|OKCANCEL|YESNO|YESNOCANCEL|RETRYCANCEL|ABORTRETRYIGNORE)(\\|MB_ICON(INFORMATION|QUESTION|EXCLAMATION|STOP))?",
                T::upper(in.args[0])))
        {
            err(l, t, T::fmt("invalid MessageBox type '%1'", { in.args[0] }));
            ok = false;
        }

        const auto sdFlag = in.flags.find("sd");
        const std::string sd =
            T::upper(sdFlag == in.flags.end() || sdFlag->second.empty() ? std::string() : sdFlag->second[0]);
        if (!ids.count(sd))
        {
            err(l, t, T::fmt("invalid /SD value '%1'", { sd }));
            ok = false;
        }

        for (std::size_t i = 2; i < in.args.size(); i += 2)
        {
            if (!ids.count(T::upper(in.args[i])))
            {
                err(l, t, T::fmt("expected IDxxx, got '%1'", { in.args[i] }));
                ok = false;
            }

            if (i + 1 >= in.args.size())
            {
                err(l, t, T::fmt("%1 needs a label", { in.args[i] }));
                ok = false;
            }
        }

        return ok;
    }

    // ---------- File ----------
    // A payload-relative path, cleaned; *ok is false for an absolute one (a drive letter is the second UTF-16 unit) or one
    // that climbs with "..".
    static std::string cleanRel(const std::string& s, bool* ok)
    {
        const std::string p = Strings::normalizePath(s);

        const std::u16string u = base::Text::toUtf16(p);
        *ok = !(p.empty() || p.starts_with('/') || (u.size() > 1 && u[1] == u':'));
        for (const std::string& x : base::Text::split(p, '/'))
        {
            if (x == "..")
            {
                *ok = false;
            }
        }

        return base::Fs::cleanPath(p);
    }

    void compileFileOp(const Line& l, const Words& toks, bool dead = false)
    {
        const OpSpec* spec = OpTable::find("File");
        Parsed p = splitArgs(l, toks, *spec);

        if (!p.ok)
        {
            return;
        }

        if (p.pos.empty())
        {
            err(l, toks[0], "File needs at least one source");
            return;
        }

        PayloadFiles::Request req;
        req.recursive = p.flags.count("r") > 0;

        for (const Word& t : p.pos)
        {
            if (Strings::hasVariables(t.text))
            {
                err(l, t, "File sources must be literal paths (resolved at compile time)");
                return;
            }

            bool ok = false;
            const std::string rel = cleanRel(Strings::unescapeLiteral(t.text).value_or(t.text), &ok);

            if (!ok)
            {
                err(l, t, T::fmt("File source '%1' must be relative to the payload and stay inside it", { t.text }));
                return;
            }

            req.sources.push_back(rel);
        }

        if (const auto x = p.flags.find("x"); x != p.flags.end())
        {
            for (const std::string& e : x->second)
            {
                req.excludes.push_back(Strings::normalizePath(e));
            }
        }

        if (const auto o = p.flags.find("oname"); o != p.flags.end())
        {
            bool ok = false;
            req.oname = cleanRel(o->second.empty() ? std::string() : o->second[0], &ok);

            if (!ok)
            {
                err(l, toks[0], "/oname must be a relative path");
                return;
            }
        }

        if (dead || !live())
        {
            return;
        }

        Instr in = instr("File");
        in.nofail = p.nofail;
        in.args = req.sources;
        Json::Array entries;

        std::string e;
        if (!payloadDir.empty() && !PayloadFiles::resolve(payloadDir, req, &entries, &e))
        {
            err(l, toks[0], e);
            return;
        }

        in.data = Json(std::move(entries));
        put(in, l);
    }

    // ---------- ${If} family ----------
    // "${Name}" -> "Name" (letters only)
    static std::optional<std::string> braced(const std::string& s)
    {
        if (s.size() < 4 || !s.starts_with("${") || s.back() != '}')
        {
            return std::nullopt;
        }

        const std::string n = s.substr(2, s.size() - 3);

        if (!std::all_of(n.begin(), n.end(), T::asciiLetter))
        {
            return std::nullopt;
        }

        return n;
    }

    void handleLogic(const Line& l, const Words& toks)
    {
        const auto kw = braced(toks[0].text);

        if (!kw)
        {
            err(l, toks[0], T::fmt("malformed ${...} keyword '%1'", { toks[0].text }));
            return;
        }

        if (blockKind == BlockKind::None)
        {
            err(l, toks[0], T::fmt("${%1} outside Section/Function", { *kw }));
            return;
        }

        const std::string k = base::Text::lower(*kw);
        if (k == "if")
        {
            beginIf(l, toks);
        }
        else if (k == "elseif")
        {
            elseIf(l, toks);
        }
        else if (k == "else")
        {
            elseBranch(l);
        }
        else if (k == "endif")
        {
            endBlock(l, Frame::If);
        }
        else if (k == "while")
        {
            beginWhile(l, toks);
        }
        else if (k == "endwhile")
        {
            endBlock(l, Frame::While);
        }
        else if (k == "foreach")
        {
            beginForEach(l, toks);
        }
        else if (k == "endforeach")
        {
            endBlock(l, Frame::ForEach);
        }
        else
        {
            err(l, toks[0], T::fmt("undefined constant ${%1}", { *kw }));
        }
    }

    std::optional<Cond> parseCond(const Line& l, const Words& toks, std::size_t from)
    {
        // split into || groups, each into && atoms
        std::vector<std::vector<Words>> groups(1, std::vector<Words>(1));

        for (std::size_t i = from; i < toks.size(); ++i)
        {
            if (!toks[i].startsQuoted && toks[i].text == "||")
            {
                groups.emplace_back(1);
                continue;
            }

            if (!toks[i].startsQuoted && toks[i].text == "&&")
            {
                groups.back().emplace_back();
                continue;
            }

            groups.back().back().push_back(toks[i]);
        }

        std::vector<Cond> orTerms;

        for (const auto& andGroup : groups)
        {
            std::vector<Cond> andTerms;

            for (const Words& atom : andGroup)
            {
                auto a = parseAtom(l, atom);

                if (!a)
                {
                    return std::nullopt;
                }

                andTerms.push_back(*a);
            }

            orTerms.push_back(foldList("and", andTerms));
        }

        return foldList("or", orTerms);
    }

    static Cond foldList(const char* kind, const std::vector<Cond>& terms)
    {
        const bool isAnd = std::string_view(kind) == "and";
        Json::Array dyn;

        for (const Cond& c : terms)
        {
            if (c.constant)
            {
                if (*c.constant != isAnd)
                {
                    return { constJson(!isAnd), !isAnd }; // and: false wins; or: true wins
                }

                continue; // neutral element
            }

            dyn.push_back(c.json);
        }

        if (dyn.empty())
        {
            return { constJson(isAnd), isAnd };
        }

        if (dyn.size() == 1)
        {
            return { dyn[0], std::nullopt };
        }

        return { object({ { "k", kind }, { "c", Json(std::move(dyn)) } }), std::nullopt };
    }

    std::optional<Cond> parseAtom(const Line& l, Words t)
    {
        if (t.empty())
        {
            err(l, "empty condition");
            return std::nullopt;
        }

        bool neg = false;

        if (!t[0].startsQuoted && t[0].text == "!")
        {
            neg = true;
            t.erase(t.begin());
        }
        else if (!t[0].startsQuoted && t[0].text.starts_with("!${"))
        {
            neg = true;
            t[0].text.erase(0, 1);
        }

        if (t.empty())
        {
            err(l, "empty condition after '!'");
            return std::nullopt;
        }

        const auto pred = t[0].startsQuoted ? std::nullopt : braced(t[0].text);
        std::optional<Cond> c = pred ? predicate(l, t, *pred) : comparison(l, t);

        if (!c || !neg)
        {
            return c;
        }

        if (c->constant)
        {
            return Cond
            {
                constJson(!*c->constant),
                !*c->constant
            };
        }

        return Cond
        {
            object({ { "k", "not" }, { "c", c->json } }),
            std::nullopt
        };
    }

    std::optional<Cond> predicate(const Line& l, const Words& t, const std::string& n)
    {
        if (n == "IsWindows" || n == "IsMacOS" || n == "IsLinux" || n == "IsHaiku")
        {
            if (t.size() != 1)
            {
                err(l, t[1], T::fmt("${%1} takes no argument", { n }));
                return std::nullopt;
            }

            const bool v = targetOs == (n == "IsWindows" ? "windows"
                                        : n == "IsMacOS" ? "macos"
                                        : n == "IsLinux" ? "linux"
                                                         : "haiku");
            return Cond
            {
                constJson(v),
                v
            };
        }

        if (n == "Silent")
        {
            if (t.size() != 1)
            {
                err(l, t[1], "${Silent} takes no argument");
                return std::nullopt;
            }

            return Cond
            {
                object({ { "k", "pred" }, { "n", "Silent" } }),
                std::nullopt
            };
        }

        if (n == "FileExists" || n == "DirExists")
        {
            if (t.size() != 2)
            {
                err(l, t[0], T::fmt("${%1} takes one path", { n }));
                return std::nullopt;
            }

            if (!checkString(l, t[1], t[1].text))
            {
                return std::nullopt;
            }

            return Cond
            {
                object({ { "k", "pred" }, { "n", n }, { "a", t[1].text } }),
                std::nullopt
            };
        }

        err(l, t[0], T::fmt("undefined constant ${%1}", { n }));
        return std::nullopt;
    }

    // value OP value; folded to a constant when both sides are literal
    std::optional<Cond> comparison(const Line& l, const Words& t)
    {
        static const std::set<std::string> ops =
        {
            "==", "!=", "<", "<=", ">", ">=", "V==", "V!=", "V<", "V<=", "V>", "V>="
        };

        if (t.size() != 3 || !ops.count(t[1].text))
        {
            err(l, t[0], "expected a condition: value OP value, ${Predicate} [arg], or ! / && / || combinations");
            return std::nullopt;
        }

        if (!checkString(l, t[0], t[0].text) || !checkString(l, t[2], t[2].text))
        {
            return std::nullopt;
        }

        const std::string& cmp = t[1].text;

        Cond c
        {
            object({ { "k", "cmp" }, { "op", cmp }, { "a", t[0].text }, { "b", t[2].text } }),
            std::nullopt
        };

        if (Strings::hasVariables(t[0].text) || Strings::hasVariables(t[2].text))
        {
            return c;
        }

        const std::string a = Strings::unescapeLiteral(t[0].text).value_or(t[0].text),
                          b = Strings::unescapeLiteral(t[2].text).value_or(t[2].text);

        if (!cmp.starts_with('V'))
        {
            const bool r = Strings::compareValues(cmp, a, b);
            return Cond
            {
                constJson(r),
                r
            };
        }

        const auto r = Strings::compareVersions(cmp, a, b);

        if (!r)
        {
            err(l, t[1], T::fmt("'%1' or '%2' is not a valid version", { a, b }));
            return std::nullopt;
        }

        return Cond
        {
            constJson(*r),
            *r
        };
    }

    // sets frame.live and emits the conditional jump
    void decide(Frame& f, const std::optional<Cond>& cond, const Line& l)
    {
        if (!f.parentLive || !cond)
        {
            f.live = false;
            return;
        }

        if (cond->constant)
        {
            f.live = *cond->constant && !f.chainTaken;

            if (f.live)
            {
                f.chainTaken = true;
            }

            return;
        }

        if (f.chainTaken)
        {
            f.live = false;
            return;
        }

        f.live = true;
        f.jf = emit(jumpIfFalse(cond->json), l); // emitted directly: the frame may not be on the stack yet
    }

    static Instr jumpIfFalse(Json cond)
    {
        Instr jf = instr("__jf");
        jf.data = std::move(cond);
        return jf;
    }

    int emit(Instr i, const Line& l)
    {
        i.line = l.line;
        i.file = l.file;
        cur.push_back(std::move(i));
        return ip() - 1;
    }

    bool nestingOk(const Line& l)
    {
        if (frames.size() < kMaxNesting)
        {
            return true;
        }

        err(l, T::fmt("blocks nested deeper than %1", { T::num(kMaxNesting) }));
        return false;
    }

    void beginIf(const Line& l, const Words& toks)
    {
        if (!nestingOk(l))
        {
            return;
        }

        const auto c = parseCond(l, toks, 1);
        Frame f;
        f.kind = Frame::If;
        f.parentLive = live();
        f.line = l.line;
        decide(f, c, l);
        frames.push_back(f);
    }

    void elseIf(const Line& l, const Words& toks)
    {
        if (frames.empty() || frames.back().kind != Frame::If || frames.back().seenElse)
        {
            err(l, "${ElseIf} without ${If}");
            return;
        }

        const auto c = parseCond(l, toks, 1);
        Frame& f = frames.back();
        closeBranch(f);
        f.live = false;
        decide(f, c, l);
    }

    void elseBranch(const Line& l)
    {
        if (frames.empty() || frames.back().kind != Frame::If || frames.back().seenElse)
        {
            err(l, "${Else} without ${If}");
            return;
        }

        Frame& f = frames.back();
        closeBranch(f);
        f.seenElse = true;
        f.live = f.parentLive && !f.chainTaken;
    }

    // at the end of an If branch: jump over the remaining branches and point the failed test here
    void closeBranch(Frame& f)
    {
        if (f.parentLive && f.live && !f.chainTaken)
        {
            cur.push_back(instr("__jmp"));
            f.endJumps.push_back(ip() - 1);
        }

        if (f.jf >= 0)
        {
            patch(f.jf, ip());
            f.jf = -1;
        }
    }

    void endBlock(const Line& l, Frame::Kind kind)
    {
        if (frames.empty() || frames.back().kind != kind)
        {
            err(l, "unexpected block terminator (no matching opener)");
            return;
        }

        const Frame f = frames.back();
        frames.pop_back();

        if (kind == Frame::If)
        {
            if (f.jf >= 0)
            {
                patch(f.jf, ip());
            }

            for (int j : f.endJumps)
            {
                patch(j, ip());
            }

            return;
        }

        if (!f.parentLive || !f.live)
        {
            return;
        }

        if (kind == Frame::ForEach)
        {
            Instr inc = instr("IntOp");
            inc.args = { f.var, "$" + f.var, "+", "1" };
            emit(inc, l);
        }

        emit(instr("__jmp", f.loopTop), l);

        if (f.jf >= 0)
        {
            patch(f.jf, ip());
        }
    }

    void beginWhile(const Line& l, const Words& toks)
    {
        if (!nestingOk(l))
        {
            return;
        }

        const auto c = parseCond(l, toks, 1);
        Frame f;
        f.kind = Frame::While;
        f.parentLive = live();
        f.line = l.line;
        f.loopTop = ip();
        decide(f, c, l);
        frames.push_back(f);
    }

    void beginForEach(const Line& l, const Words& toks)
    {
        if (!nestingOk(l))
        {
            return;
        }

        Frame f;
        f.kind = Frame::ForEach;
        f.parentLive = live();
        f.line = l.line;
        bool ok = toks.size() == 4;

        if (!ok)
        {
            err(l, "${ForEach} expects: ${ForEach} $var from to");
        }
        else
        {
            const std::string u = toks[1].text.starts_with('$') ? T::upper(toks[1].text.substr(1)) : std::string();
            if (!toks[1].text.starts_with('$') || !varKnown(u) || Names::readOnly(u))
            {
                err(l, toks[1], "first argument must be a writable variable");
                ok = false;
            }

            ok = checkString(l, toks[2], toks[2].text) && ok;
            ok = checkString(l, toks[3], toks[3].text) && ok;
        }

        if (!ok || !f.parentLive)
        {
            f.live = false;
            frames.push_back(f);
            return;
        }

        f.var = T::upper(toks[1].text.substr(1));
        Instr init = instr("StrCpy");
        init.args = { f.var, toks[2].text };
        emit(init, l);
        f.loopTop = ip();
        f.jf = emit(
            jumpIfFalse(object({ { "k", "cmp" }, { "op", "<=" }, { "a", "$" + f.var }, { "b", toks[3].text } })), l);
        f.live = true;
        frames.push_back(f);
    }
};

} // namespace

std::optional<Target> Target::parse(std::string_view id)
{
    const std::size_t dash = id.find('-');

    if (dash == std::string_view::npos || id.find('-', dash + 1) != std::string_view::npos)
    {
        return std::nullopt;
    }

    const std::string_view os = id.substr(0, dash), arch = id.substr(dash + 1);

    static constexpr std::string_view kOld[] =
    {
        "windows9x-x86", "windowsnt-x86", "macosx-x86", "macosx-ppc", "macos9-ppc", "macos9-m68k"
    };

    if (std::find(std::begin(kOld), std::end(kOld), id) != std::end(kOld))
    {
        return Target
        {
            Program::family(id),
            std::string(arch),
            std::string(os)
        };
    }

    if (os != "windows" && os != "macos" && os != "linux" && os != "haiku")
    {
        return std::nullopt;
    }

    if (arch != "x64" && arch != "arm64" && arch != "x86")
    {
        return std::nullopt;
    }

    return Target
    {
        std::string(os),
        std::string(arch)
    };
}

bool isBuiltinVariable(const std::string& u)
{
    return Names::builtin(u) || Names::isRegister(u);
}

bool isReadOnlyVariable(const std::string& u)
{
    return Names::readOnly(u);
}

// The compile as the corpus recorder keeps it (a custom reader is wrapped so what it returns is kept too).
class CorpusTap
{
public:
    explicit CorpusTap(const CompileOptions& o)
        : m_options(o)
    {
        if (!CorpusRecorder::active() || !o.readFile)
        {
            return;
        }

        auto reads = m_reads;
        auto inner = o.readFile;
        m_options.readFile = [reads, inner](const std::string& path)
        {
            const auto d = inner(path);
            (*reads)[path] = d;
            return d;
        };
    }

    const CompileOptions& options() const { return m_options; }

    void record(const std::string& name, std::string_view source, const CompileOptions& given,
                const CompileResult& r) const
    {
        if (!CorpusRecorder::active())
        {
            return;
        }

        CorpusRecorder::Compile c;
        c.name = name;
        c.source = std::string(source);
        c.target = given.target.id();
        c.includeRoot = given.includeRoot;
        c.payloadDir = given.payloadDir;
        c.defines = given.defines;
        c.customReader = bool(given.readFile);
        c.reads = *m_reads;

        for (const Diagnostic& d : r.diagnostics)
        {
            c.diagnostics.push_back(d.toString());
        }

        if (r.program)
        {
            c.programJson = r.program->dump();
        }

        CorpusRecorder::record(c);
    }

private:
    CompileOptions m_options;
    std::shared_ptr<std::map<std::string, std::optional<std::string>>> m_reads =
        std::make_shared<std::map<std::string, std::optional<std::string>>>();
};

CompileResult compileSource(const std::string& name, std::string_view source, const CompileOptions& given)
{
    const CorpusTap tap(given);
    const CompileOptions& o = tap.options();
    PreprocessOptions po;
    po.defines = o.defines;
    po.defines["OS"] = o.target.os;
    po.defines["ARCH"] = o.target.arch;
    po.includeRoot = o.includeRoot;
    po.readFile = o.readFile;
    Compiler c(o, Preprocessor::run(name, source, po));
    CompileResult r = c.run();
    tap.record(name, source, given, r);
    return r;
}

CompileResult compileFile(const std::string& path, const CompileOptions& o)
{
    const auto text = base::Fs::readFile(path, 4 * 1024 * 1024);

    if (!text)
    {
        CompileResult r;
        Diagnostic d;
        d.file = path;
        d.line = 1;
        d.message = "cannot read script (missing or larger than 4 MiB)";
        r.diagnostics.push_back(d);
        return r;
    }

    const std::string absolute = base::Fs::absolutePath(path);
    CompileOptions opts = o;

    if (opts.includeRoot.empty())
    {
        opts.includeRoot = absolute.substr(0, absolute.rfind('/') == 0 ? 1 : absolute.rfind('/'));
    }

    return compileSource(absolute, *text, opts);
}

std::vector<Diagnostic> lintSource(const std::string& name, std::string_view source, CompileOptions o)
{
    std::vector<Diagnostic> all;

    std::set<std::string> seen;
    for (const char* os : { "windows", "macos", "linux", "haiku" })
    {
        o.target = Target
        {
            os,
            "x64"
        };

        for (const Diagnostic& d : compileSource(name, source, o).diagnostics)
        {
            if (seen.insert(d.toString()).second)
            {
                all.push_back(d);
            }
        }
    }

    return all;
}

std::vector<Diagnostic> lintFile(const std::string& path, const CompileOptions& o)
{
    std::vector<Diagnostic> all;

    std::set<std::string> seen;
    for (const char* os : { "windows", "macos", "linux", "haiku" })
    {
        CompileOptions c = o;

        c.target = Target
        {
            os,
            "x64"
        };

        for (const Diagnostic& d : compileFile(path, c).diagnostics)
        {
            if (seen.insert(d.toString()).second)
            {
                all.push_back(d);
            }
        }
    }

    return all;
}

} // namespace updraft::uds
