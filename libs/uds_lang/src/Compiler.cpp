#include "updraft/uds/Compiler.h"

#include "Compiler.h"
#include "Cond.h"
#include "CorpusRecorder.h"
#include "CorpusTap.h"
#include "Line.h"
#include "Names.h"
#include "Patterns.h"
#include "PayloadDisk.h"
#include "PayloadFiles.h"
#include "ScriptText.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Regex.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Url.h"
#include "updraft/base/Version.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/CompileResult.h"
#include "updraft/uds/Lexer.h"
#include "updraft/uds/OpSpec.h"
#include "updraft/uds/OpTable.h"
#include "updraft/uds/PreprocessOptions.h"
#include "updraft/uds/Preprocessor.h"
#include "updraft/uds/ScriptWords.h"
#include "updraft/uds/Strings.h"
#include "updraft/uds/Target.h"
#include "updraft/uds/Token.h"
#include "Word.h"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <map>
#include <set>

namespace updraft::uds
{

Compiler::Words Compiler::tokenize(const std::string& line, std::string* error)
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

base::Json Compiler::object(std::initializer_list<std::pair<const char*, base::Json>> entries)
{
    base::Json::Object object;

    for (const auto& [k, v] : entries)
    {
        object[k] = v;
    }

    return base::Json(std::move(object));
}

CompileResult Compiler::run()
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

    CompileResult result;
    result.diagnostics = diags;

    if (!hasErrors(diags))
    {
        result.program = prog;
    }

    return result;
}

bool Compiler::checkString(const Line& l, const Word& t, const std::string& s)
{
    std::string text;

    const auto onVar = [&](const std::string& n)
    {
        return varKnown(n);
    };

    if (Strings::validateInterpolation(s, onVar, &text))
    {
        return true;
    }

    err(l, t, text);
    return false;
}

int Compiler::put(Instr i, const Line& l)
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

void Compiler::prescan()
{
    for (const Line& l : lines)
    {
        const Words words = tokenize(l.text);

        if (words.empty())
        {
            continue;
        }

        const std::string lower = T::lower(words[0].text);
        if (lower == "function" && words.size() >= 2)
        {
            declareFunction(l, words[1]);
        }
        else if (lower == "langstring" && words.size() >= 2)
        {
            declareVar(l, words[1], "invalid LangString name '%1'");
        }
        else if (lower == "var")
        {
            declareVars(l, words);
        }
    }
}

void Compiler::declareVars(const Line& l, const Words& words)
{
    for (std::size_t i = 1; i < words.size(); ++i)
    {
        if (!T::ieq(words[i].text, "/GLOBAL"))
        {
            declareVar(l, words[i], "invalid variable name '%1'");
        }
    }
}

void Compiler::declareFunction(const Line& l, const Word& n)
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

void Compiler::declareVar(const Line& l, const Word& w, const char* invalid)
{
    const std::string upper = T::upper(w.text);
    if (!Names::upperIdent(upper))
    {
        err(l, w, T::fmt(invalid, { w.text }));
    }
    else if (Names::builtin(upper) || Names::isRegister(upper))
    {
        err(l, w, T::fmt("'%1' is a built-in variable", { w.text }));
    }
    else
    {
        addVar(upper);
    }
}

void Compiler::closeBlock(const Line* l)
{
    if (!frames.empty())
    {
        const Frame& frame = frames.back();

        diag(lines.empty() ? Line{} : (l ? *l : lines.back()), 1,
             T::fmt("unclosed ${%1} (opened at line %2)",
             {
                 frame.kind == Frame::If      ? "If"
                 : frame.kind == Frame::While ? "While"
                                              : "ForEach",
                 T::num(frame.line)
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

void Compiler::resolveLabels()
{
    for (const Fixup& f : fixups)
    {
        const auto it = labels.find(T::lower(f.label));

        if (it == labels.end())
        {
            diags.push_back(
                make(f.file, f.line, f.col, Diagnostic::Severity::Error, T::fmt("undefined label '%1'", { f.label })));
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

void Compiler::finish()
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
        else if (r.kind == "desktop")
        {
            prog.minFormat = std::max(prog.minFormat, 5);
        }

        checkRequiredSection(r);
    }

    if (inCustomPage)
    {
        diags.push_back(make(lines.empty() ? 0 : lines.back().file, lines.empty() ? 0 : lines.back().line, 1,
                             Diagnostic::Severity::Error, T::fmt("Page custom '%1' without PageEnd", { curPage.id })));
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

// An older setup would take the requirement of one part for one of the whole package: format 5.
void Compiler::checkRequiredSection(const RequirementIR& r)
{
    if (r.section.empty())
    {
        return;
    }

    prog.minFormat = std::max(prog.minFormat, 5);

    const auto matches = [&](const SectionIR& s)
    {
        return T::ieq(s.id, r.section);
    };

    const auto found = std::find_if(prog.sections.begin(), prog.sections.end(), matches);
    if (found == prog.sections.end() || found->required)
    {
        diags.push_back(
            make(r.file, r.line, 1, Diagnostic::Severity::Error,
                 T::fmt("Requires /section needs the id of a section that is not /required: '%1'", { r.section })));
    }
}

void Compiler::checkSectionUndo(const SectionUndoUse& u)
{
    const std::string id = u.name.substr(3);

    const auto matches = [&](const SectionIR& s)
    {
        return T::ieq(s.id, id) || (s.id.empty() && T::ieq(s.name, id));
    };

    const bool found = std::any_of(prog.sections.begin(), prog.sections.end(), matches);
    if (!found)
    {
        diags.push_back(
            make(u.file, u.line, u.col, Diagnostic::Severity::Error,
                 T::fmt("unknown callback '%1' (un.<section id> needs a section with that id)", { u.name })));
    }
}

void Compiler::requiresDirective(const Line& l, const Words& t)
{
    if (t.size() < 2 || (t.size() < 3 && T::lower(t[1].text) != "desktop"))
    {
        err(l, "expected: Requires os|desktop|diskspace|memory|runtime|command|check ...");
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
            "desktop",
            &Compiler::requiresDesktop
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

    const auto found = kinds.find(r.kind);

    if (found == kinds.end())
    {
        err(l, t[1],
            T::fmt("Requires: unknown kind '%1' (os, desktop, diskspace, memory, runtime, command, check)",
                   { t[1].text }));
        return;
    }

    if ((this->*found->second)(l, t, pos, &r))
    {
        prog.requirements.push_back(r);
    }
}

// Every flag here has a value; what is no flag goes to `pos`.
bool Compiler::flagsWithValues(const Line& l, const Words& t, std::size_t from, std::vector<std::string>* pos,
                               const TakeFlag& take)
{
    for (std::size_t i = from; i < t.size(); ++i)
    {
        if (t[i].startsQuoted || !t[i].text.starts_with('/'))
        {
            pos->push_back(t[i].text);
            continue;
        }

        if (i + 1 >= t.size())
        {
            err(l, t[i], T::fmt("%1 needs a value", { t[i].text }));
            return false;
        }

        const Word& flag = t[i];
        if (!take(flag, T::lower(flag.text), t[++i]))
        {
            return false;
        }
    }

    return true;
}

bool Compiler::requiresFlags(const Line& l, const Words& t, RequirementIR* r, std::vector<std::string>* pos)
{
    const auto take = [&](const Word& flag, const std::string& fl, const Word& word)
    {
        if (fl == "/dir" && r->kind == "diskspace")
        {
            r->dir = word.text;
        }
        else if (fl == "/installer" && r->kind == "runtime")
        {
            r->installer = word.text;
        }
        else if (fl == "/args" && r->kind == "runtime")
        {
            r->installerArgs = word.text;
        }
        else if (fl == "/section")
        {
            r->section = word.text;
        }
        else if (fl == "/detect" && (r->kind == "runtime" || r->kind == "command"))
        {
            r->detect = word.text;
        }
        else
        {
            err(l, flag, T::fmt("Requires %1 has no flag %2", { r->kind, flag.text }));
            return false;
        }

        if (fl != "/dir" && fl != "/args" && Strings::hasVariables(word.text))
        {
            err(l, word, T::fmt("Requires %1 must be literal", { fl }));
            return false;
        }

        return true;
    };

    return flagsWithValues(l, t, 2, pos, take);
}

bool Compiler::requiresOs(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r)
{
    for (const std::string& p : pos)
    {
        if (!Patterns::matches("(?i)(windows|macos|linux)(>=(\\d+(\\.\\d+)*))?", p))
        {
            err(l, T::fmt("Requires os takes \"windows\", \"macos\" or \"linux\", optionally with >=VERSION (got '%1')",
                          { p }));
            return false;
        }
    }

    r->args = pos;
    return true;
}

bool Compiler::requiresDesktop(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR*)
{
    if (!pos.empty())
    {
        err(l, "Requires desktop takes nothing else");
        return false;
    }

    return true;
}

bool Compiler::requiresDiskSpace(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r)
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

bool Compiler::requiredBytes(const Line& l, const std::vector<std::string>& pos, RequirementIR* r)
{
    if (pos.size() != 1 || !Patterns::matches("(?i)(\\d+(?:\\.\\d+)?)\\s*(B|KB|MB|GB|TB)?", pos[0]))
    {
        err(l, T::fmt("Requires %1 takes one size such as 500MB", { r->kind }));
        return false;
    }

    const std::string& one = pos[0];
    const std::size_t numberEnd = one.find_first_not_of("0123456789.");
    const std::string number = one.substr(0, numberEnd);
    const std::size_t unitAt =
        numberEnd == std::string::npos ? one.size() : one.find_first_not_of(" \t\n\v\f\r", numberEnd);
    const std::string unit = T::upper(unitAt == std::string::npos ? std::string() : one.substr(unitAt));
    const double mult = unit == "TB" ? 1e12 : unit == "GB" ? 1e9 : unit == "MB" ? 1e6 : unit == "KB" ? 1e3 : 1;
    const double bytes = std::strtod(number.c_str(), nullptr) * mult; // saturates, as the conversion did on arm64

    r->args =
    {
        T::num(bytes >= 9223372036854775808.0 ? std::numeric_limits<std::int64_t>::max()
                                              : std::int64_t(bytes))
    };
    return true;
}

bool Compiler::requiresRuntime(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r)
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

bool Compiler::outsidePayload(const std::string& clean)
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

bool Compiler::payloadInstaller(const Line& l, RequirementIR* r)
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

bool Compiler::requiresCommand(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r)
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

bool Compiler::requiresCheck(const Line& l, const Words& t, const std::vector<std::string>& pos, RequirementIR* r)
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

void Compiler::activationDirective(const Line& l, const Words& t)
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

bool Compiler::activationFlags(const Line& l, const Words& t, ActivationIR* a, std::vector<std::string>* pos)
{
    const auto take = [&](const Word& flag, const std::string& fl, const Word& word)
    {
        if (Strings::hasVariables(word.text))
        {
            err(l, word, T::fmt("Activation %1 must be literal", { fl }));
            return false;
        }

        const FlagResult result = activationFlag(l, fl, word, a);

        if (result == FlagResult::Unknown)
        {
            err(l, flag, T::fmt("unknown Activation flag '%1'", { flag.text }));
        }

        return result == FlagResult::Ok;
    };

    return flagsWithValues(l, t, 1, pos, take);
}

Compiler::FlagResult Compiler::activationFlag(const Line& l, const std::string& fl, const Word& v, ActivationIR* a)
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

bool Compiler::allowedUrl(const std::string& text)
{
    const auto url = base::Url::parse(text);

    if (!url || url->host().empty())
    {
        return false;
    }

    const bool local = url->host() == "localhost" || url->host() == "127.0.0.1";

    return url->scheme() == "https" || (url->scheme() == "http" && local);
}

bool Compiler::deactivateAuto(const Line& l, const std::string& activateUrl, ActivationIR* a)
{
    const auto url = base::Url::parse(activateUrl);

    if (!url || !url->path().ends_with("/activate"))
    {
        err(l, "/deactivate auto needs an activation URL ending in /activate; give the URL instead");
        return false;
    }

    const std::string text = url->toString();
    std::string tail = url->path();

    if (url->hasQuery())
    {
        tail += '?' + url->query();
    }

    if (url->hasFragment())
    {
        tail += '#' + url->fragment();
    }

    const std::string head = text.substr(0, text.size() - tail.size());

    a->deactivateUrl =
        head + url->path().substr(0, url->path().size() - 8) + "deactivate" + tail.substr(url->path().size());
    return true;
}

void Compiler::checkActivation()
{
    const ActivationIR& activation = prog.activation;

    if (!activation.enabled())
    {
        return;
    }

    const auto fail = [&](const std::string& message)
    {
        diags.push_back(make(activationFile, activationLine, 1, Diagnostic::Severity::Error, message));
    };

    const auto isItsPage = [&](const PageIR& page)
    {
        return page.type == "custom" && T::ieq(page.id, activation.page);
    };

    const auto page = std::find_if(prog.pages.begin(), prog.pages.end(), isItsPage);

    if (page == prog.pages.end())
    {
        return fail(T::fmt("Activation: no custom page '%1'", { activation.page }));
    }

    const auto isKey = [&](const FieldIR& field)
    {
        return field.var == activation.keyVar;
    };

    const auto key = std::find_if(page->fields.begin(), page->fields.end(), isKey);

    if (key == page->fields.end())
    {
        return fail(T::fmt("Activation: page '%1' has no field %2", { activation.page, activation.keyVar }));
    }

    if (key->kind != "text")
    {
        fail(T::fmt("Activation /key %1 must be a text field", { activation.keyVar }));
    }
    else if (!key->showIf.empty())
    {
        fail(T::fmt("Activation /key %1 cannot depend on /if", { activation.keyVar }));
    }
    else if (T::has(activation.outVars, activation.keyVar))
    {
        fail("Activation /out cannot overwrite the key");
    }
}

void Compiler::checkValidator(const ValidatorUse& use)
{
    const auto fail = [&](std::string msg)
    {
        if (use.page == "@requires")
        {
            msg = base::Text::replaceAll(msg, "page '@requires': validate function", "Requires check");
            msg = base::Text::replaceAll(msg, "page '@requires'", "Requires check");
            msg = base::Text::replaceAll(msg, "validate functions may", "check functions may");
        }

        diags.push_back(make(use.file, use.line, use.col, Diagnostic::Severity::Error, msg));
    };

    const int root = prog.functionIndex(use.func);

    if (root < 0)
    {
        fail(T::fmt("page '%1': undefined validate function '%2'", { use.page, use.func }));
        return;
    }

    if (prog.functions[std::size_t(root)].name.starts_with('.'))
    {
        fail(T::fmt("page '%1': a callback (%2) cannot be a validate function", { use.page, use.func }));
        return;
    }

    const Instr* forbidden = firstForbidden(root);

    if (!forbidden)
    {
        return;
    }

    const std::string where = forbidden->file >= 0 && forbidden->file < int(prog.sources.size())
                                  ? T::fileName(prog.sources[std::size_t(forbidden->file)])
                                  : std::string();

    // the line number goes in as Qt's chained arg() put it: into the lowest %N left, which a name may hold
    fail(T::qtArg(
        T::fmt("page '%1': validate function '%2' uses %3 (%4:%5); validate functions may only read and compare",
               { use.page, use.func, forbidden->op, where }),
        T::num(forbidden->line)));
}

const Instr* Compiler::firstForbidden(int function) const
{
    std::vector<int> todo{ function };
    std::set<int> seen{ function };
    while (!todo.empty())
    {
        const int last = todo.back();

        todo.pop_back();

        if (const Instr* found = firstForbidden(prog.functions[std::size_t(last)].code, &seen, &todo))
        {
            return found;
        }
    }

    return nullptr;
}

const Instr* Compiler::firstForbidden(const std::vector<Instr>& code, std::set<int>* seen, std::vector<int>* todo)
{
    for (const Instr& in : code)
    {
        const bool calls = in.op == "Call";

        if (calls && in.target >= 0 && seen->insert(in.target).second)
        {
            todo->push_back(in.target);
        }

        if (!calls && !onlyReads(in))
        {
            return &in;
        }
    }

    return nullptr;
}

bool Compiler::onlyReads(const Instr& in)
{
    if (in.op.starts_with("__") || in.op == "Return" || in.op == "Abort")
    {
        return true;
    }

    if (in.op == "Quit" || in.op == "MessageBox" || in.op == "RebootRequired")
    {
        return false;
    }

    const OpSpec* spec = OpTable::find(in.op);

    return spec && !spec->mutating;
}

void Compiler::handle(const Line& l)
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

bool Compiler::labelDefinition(const Line& l, const Words& toks)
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

    const std::string lower = base::Text::lower(name);

    if (labels.count(lower))
    {
        err(l, toks[0], T::fmt("label '%1' defined twice", { name }));
        return true;
    }

    labels[lower] = ip();
    return true;
}

std::string Compiler::platformSuffix(std::string* cmd)
{
    std::string suffixOs;

    for (const char* os : { "windows", "macos", "linux", "haiku", "riscos" })
    {
        const std::string suf = std::string(".") + os;
        const std::u16string wide = base::Text::toUtf16(*cmd);

        if (wide.size() <= suf.size() || !T::ieq(base::Text::fromUtf16(wide.substr(wide.size() - suf.size())), suf))
        {
            continue;
        }

        suffixOs = os;

        *cmd = base::Text::fromUtf16(wide.substr(0, wide.size() - suf.size()));
    }

    return suffixOs;
}

void Compiler::handleCommand(const Line& l, const Words& toks)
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

bool Compiler::controlCommand(const Line& l, const Words& toks, const std::string& cmd, const std::string& lc)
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

        const int functionIndex = prog.functionIndex(toks[1].text);

        if (functionIndex < 0)
        {
            err(l, toks[1], T::fmt("undefined function '%1'", { toks[1].text }));
            return true;
        }

        put(instr("Call", functionIndex), l);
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

        Instr currentInstr = instr("Abort");

        if (toks.size() == 2 && checkString(l, toks[1], toks[1].text))
        {
            currentInstr.args.push_back(toks[1].text);
        }

        put(currentInstr, l);
    }
    else
    {
        return false;
    }

    return true;
}

void Compiler::validateOnly(const Line& l, const Words& toks, const std::string& lc)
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

const std::map<std::string, Compiler::HeaderHandler>& Compiler::headerHandlers()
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

    return handlers;
}

void Compiler::header(const Line& l, Words t, const std::string& lc, const std::string& suffixOs)
{
    if (const auto found = headerHandlers().find(lc); found != headerHandlers().end())
    {
        (this->*found->second)(l, t, lc, suffixOs);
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

bool Compiler::need(const Line& l, const Words& t, std::size_t n)
{
    if (t.size() == n + 1)
    {
        return true;
    }

    err(l, T::fmt("%1 expects %2 argument(s)", { t[0].text, T::num(std::int64_t(n)) }));
    return false;
}

void Compiler::headerProduct(const Line& l, Words& t, const std::string&, const std::string&)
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

void Compiler::headerVersion(const Line& l, Words& t, const std::string&, const std::string&)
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

void Compiler::headerInstallDir(const Line& l, Words& t, const std::string&, const std::string& suffixOs)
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

void Compiler::headerExecLevel(const Line& l, Words& t, const std::string&, const std::string&)
{
    if (!need(l, t, 1))
    {
        return;
    }

    const std::string lower = T::lower(t[1].text);

    if (lower != "admin" && lower != "user")
    {
        err(l, t[1], "RequestExecutionLevel must be 'admin' or 'user'");
        return;
    }

    prog.execLevel = lower;
}

void Compiler::headerWizardArt(const Line& l, Words& t, const std::string& lc, const std::string& suffixOs)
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
        err(l, t[1], T::fmt("%1 '%2' must be relative to the payload and stay inside it", { t[0].text, t[1].text }));
        return;
    }

    if (!T::has({ "png", "jpg", "jpeg", "bmp" }, T::lower(T::suffix(rel))))
    {
        err(l, t[1], T::fmt("%1 must be a .png, .jpg or .bmp image", { t[0].text }));
        return;
    }

    if (!payloadDir.empty())
    {
        // with a payload at hand, the file must be in it
        const std::string root = PayloadDisk::canonical(payloadDir);
        const std::string canon = rel.starts_with(':') ? std::string() : PayloadDisk::canonical(payloadDir + '/' + rel);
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

void Compiler::headerBundleId(const Line& l, Words& t, const std::string&, const std::string&)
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

void Compiler::headerColor(const Line& l, Words& t, const std::string&, const std::string& suffixOs)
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

void Compiler::headerLangString(const Line& l, Words& t, const std::string&, const std::string&)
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

void Compiler::headerPageEnd(const Line& l, Words&, const std::string&, const std::string&)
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

void Compiler::headerField(const Line& l, Words& t, const std::string&, const std::string&)
{
    if (!inCustomPage)
    {
        err(l, "Field is only allowed between 'Page custom' and 'PageEnd'");
        return;
    }

    customField(l, t);
}

void Compiler::headerPage(const Line& l, Words& t, const std::string&, const std::string& suffixOs)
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

void Compiler::beginCustomPage(const Line& l, Words& t, const std::string& suffixOs)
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
            err(l, t[i], T::fmt("unknown or incomplete Page flag '%1' (expected /validate Function)", { t[i].text }));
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

void Compiler::customField(const Line& l, const Words& t)
{
    if (pageSkipped)
    {
        return;
    }

    FieldIR field;
    Words pos;

    if (!fieldFlags(l, t, &field, &pos))
    {
        return;
    }

    if (pos.size() < 3 || pos.size() > 4)
    {
        err(l, "expected: Field <text|check|dir|combo|radio> VAR \"label\" [\"default\"] [flags]");
        return;
    }

    if (fieldVariable(l, pos, &field) && fieldTexts(l, pos, &field) && fieldChoices(l, pos, &field))
    {
        curPage.fields.push_back(field);
    }
}

bool Compiler::fieldVariable(const Line& l, const Words& pos, FieldIR* field)
{
    field->kind = T::lower(pos[0].text);

    if (!T::has(ScriptWords::fieldKinds(), field->kind))
    {
        err(l, pos[0], T::fmt("unknown field kind '%1'", { pos[0].text }));
        return false;
    }

    field->var = T::upper(pos[1].text);

    if (!varSet.count(field->var))
    {
        err(l, pos[1], T::fmt("field variable '%1' must be declared with Var", { pos[1].text }));
        return false;
    }

    for (const FieldIR& other : curPage.fields)
    {
        if (other.var == field->var)
        {
            err(l, pos[1], T::fmt("variable '%1' is bound by two fields of this page", { pos[1].text }));
            return false;
        }
    }

    return true;
}

bool Compiler::fieldTexts(const Line& l, const Words& pos, FieldIR* field)
{
    field->label = pos[2].text;

    if (pos.size() == 4)
    {
        field->def = pos[3].text;
    }

    return checkString(l, pos[2], field->label) && (pos.size() != 4 || checkString(l, pos[3], field->def));
}

bool Compiler::fieldChoices(const Line& l, const Words& pos, FieldIR* field)
{
    const bool choice = field->kind == "combo" || field->kind == "radio";

    if (choice && field->options.size() < 2)
    {
        err(l, T::fmt("%1 fields need /options \"a|b|...\" with at least two choices", { field->kind }));
        return false;
    }

    if (!choice && !field->options.empty())
    {
        err(l, "/options only applies to combo and radio fields");
        return false;
    }

    if (field->kind == "check" && !field->pattern.empty())
    {
        err(l, "/pattern does not apply to check fields");
        return false;
    }

    if (choice && field->def.empty())
    {
        field->def = field->options.front();
    }

    if (choice && !T::has(field->options, field->def))
    {
        err(l, pos.back(), T::fmt("default '%1' is not one of the options", { field->def }));
        return false;
    }

    return true;
}

bool Compiler::fieldFlags(const Line& l, const Words& t, FieldIR* field, Words* pos)
{
    for (std::size_t i = 1; i < t.size(); ++i)
    {
        if (t[i].startsQuoted || !t[i].text.starts_with('/'))
        {
            pos->push_back(t[i]);
            continue;
        }

        const std::string flag = T::lower(t[i].text);
        const bool hasValue = i + 1 < t.size();
        bool ok = true;

        if (flag == "/required")
        {
            field->required = true;
        }
        else if (flag == "/if" && hasValue)
        {
            ok = fieldCondition(l, t[++i], field);
        }
        else if (flag == "/pattern" && hasValue)
        {
            ok = fieldPattern(l, t[++i], field);
        }
        else if (flag == "/options" && hasValue)
        {
            const Word& word = t[++i];

            ok = checkString(l, word, word.text);
            field->options = T::splitNonEmpty(word.text, '|');
        }
        else
        {
            err(l, t[i], T::fmt("unknown or incomplete Field flag '%1'", { t[i].text }));
            ok = false;
        }

        if (!ok)
        {
            return false;
        }
    }

    return true;
}

// Shown only while a checkbox above it on this page is ticked.
bool Compiler::fieldCondition(const Line& l, const Word& word, FieldIR* field)
{
    const std::string control = T::upper(word.text);

    const auto isControl = [&](const FieldIR& other)
    {
        return other.var == control;
    };

    const auto it = std::find_if(curPage.fields.begin(), curPage.fields.end(), isControl);
    if (it == curPage.fields.end() || it->kind != "check")
    {
        err(l, word, T::fmt("/if needs a check field earlier on this page, not '%1'", { word.text }));
        return false;
    }

    field->showIf = control;
    return true;
}

bool Compiler::fieldPattern(const Line& l, const Word& word, FieldIR* field)
{
    if (!checkString(l, word, word.text))
    {
        return false;
    }

    if (!base::Regex::compile(word.text))
    {
        err(l, word, T::fmt("invalid regular expression '%1'", { word.text }));
        return false;
    }

    field->pattern = word.text;
    return true;
}

void Compiler::beginSection(const Line& l, const Words& t)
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

        const std::string lower = T::lower(t[i].text);
        if (lower == "/o")
        {
            curSection.optional = true;
        }
        else if (lower == "/required")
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

void Compiler::endSection(const Line& l)
{
    if (blockKind != BlockKind::Section)
    {
        err(l, "SectionEnd without Section");
        return;
    }

    closeBlock(&l);
}

void Compiler::beginFunction(const Line& l, const Words& t)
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

    const std::string& text = t[1].text;

    if (!Names::ascii(text, false, "_.", "_."))
    {
        err(l, t[1], T::fmt("invalid function name '%1'", { text }));
    }

    const bool undo =
        text.size() >= 3 && (text[0] | 0x20) == 'u' && (text[1] | 0x20) == 'n' && text[2] == '.'; // "un." in any case
    if ((text.starts_with('.') || undo) && !T::hasIgnoreCase(ScriptWords::callbacks(), text))
    {
        // un.<section id>: runs when Modify removes that section (checked in finish(), sections may come later)
        if (undo && text.size() > 3)
        {
            sectionUndoFns.push_back({ text, l.file, l.line, t[1].col + l.colOffset });
        }
        else
        {
            err(l, t[1], T::fmt("unknown callback '%1'", { text }));
        }
    }

    curFunction = prog.functionIndex(text);
    openBlock(BlockKind::Function, l);
}

void Compiler::endFunction(const Line& l)
{
    if (blockKind != BlockKind::Function)
    {
        err(l, "FunctionEnd without Function");
        return;
    }

    closeBlock(&l);
}

bool Compiler::flagWord(const std::string& s, std::string* name, std::optional<std::string>* value)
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

Compiler::Parsed Compiler::splitArgs(const Line& l, const Words& t, const OpSpec& spec)
{
    Parsed parsed;

    for (std::size_t i = 1; parsed.ok && i < t.size(); ++i)
    {
        if (!takeFlag(l, t, spec, &i, &parsed))
        {
            parsed.pos.push_back(t[i]);
        }
    }

    return parsed;
}

bool Compiler::takeFlag(const Line& l, const Words& t, const OpSpec& spec, std::size_t* i, Parsed* parsed)
{
    const Word& word = t[*i];
    std::string name;
    std::optional<std::string> value;

    if (word.startsQuoted || !flagWord(word.text, &name, &value))
    {
        return false;
    }

    if (name == "nofail")
    {
        parsed->nofail = true;
        return true;
    }

    const auto found = spec.flags.find(name);

    if (found == spec.flags.end())
    {
        return false;
    }

    if (value)
    {
        parsed->flags[name].push_back(*value);
    }
    else if (found->second != 1)
    {
        parsed->flags[name].push_back("1");
    }
    else if (*i + 1 >= t.size())
    {
        err(l, word, T::fmt("flag /%1 needs a value", { name }));
        parsed->ok = false;
    }
    else
    {
        parsed->flags[name].push_back(t[++*i].text);
    }

    return true;
}

std::string Compiler::arityText(const OpSpec& spec) const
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

void Compiler::compileOp(const Line& l, const Words& toks, const std::string& lc, bool liveCmd)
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

    const Parsed parsed = splitArgs(l, toks, *spec);

    if (!parsed.ok || !argumentsFit(l, toks[0], *spec, parsed))
    {
        return;
    }

    if (lc == "macapplication")
    {
        prog.minFormat = std::max(prog.minFormat, 5); // unknown to an older setup
    }

    Instr in;
    in.op = spec->name;
    in.nofail = parsed.nofail;
    in.flags = parsed.flags;
    bool ok = true;

    for (int i = 0; i < int(parsed.pos.size()); ++i)
    {
        ok = opArgument(l, *spec, i, parsed.pos[std::size_t(i)], &in) && ok;
    }

    ok = checkFlagValues(l, toks[0], parsed) && ok;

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

bool Compiler::argumentsFit(const Line& l, const Word& command, const OpSpec& spec, const Parsed& parsed)
{
    const int count = int(parsed.pos.size());
    if (count < spec.minArgs || (spec.maxArgs >= 0 && count > spec.maxArgs))
    {
        err(l, command, T::fmt("%1 expects %2 argument(s), got %3", { spec.name, arityText(spec), T::num(count) }));
        return false;
    }

    if (spec.requiresSD && !parsed.flags.count("sd"))
    {
        err(l, command, T::fmt("%1 requires /SD <default> (unattended installs cannot answer it)", { spec.name }));
        return false;
    }

    return true;
}

bool Compiler::checkFlagValues(const Line& l, const Word& command, const Parsed& parsed)
{
    bool ok = true;

    for (const auto& [name, values] : parsed.flags)
    {
        for (const std::string& value : values)
        {
            ok = (value == "1" || checkString(l, command, value)) && ok;
        }
    }

    return ok;
}

bool Compiler::opArgument(const Line& l, const OpSpec& spec, int i, const Word& t, Instr* in)
{
    if (spec.isOutVar(i))
    {
        if (!t.text.starts_with('$'))
        {
            err(l, t, T::fmt("argument %1 must be a variable (e.g. $0)", { T::num(i + 1) }));
            return false;
        }

        const std::string upper = T::upper(t.text.substr(1));

        if (!varKnown(upper))
        {
            err(l, t, T::fmt("undefined variable $%1", { upper }));
            return false;
        }

        if (Names::readOnly(upper))
        {
            err(l, t, T::fmt("$%1 is read-only", { upper }));
            return false;
        }

        in->args.push_back(upper);
        return true;
    }

    in->args.push_back(t.text); // a label is patched once the block closes
    return spec.isLabel(i) || checkString(l, t, t.text);
}

bool Compiler::validateMessageBox(const Line& l, const Word& t, const Instr& in)
{
    static const std::set<std::string> ids = { "IDOK", "IDCANCEL", "IDYES", "IDNO", "IDRETRY", "IDABORT", "IDIGNORE" };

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

std::string Compiler::cleanRel(const std::string& s, bool* ok)
{
    const std::string normalizePath = Strings::normalizePath(s);

    const std::u16string wide = base::Text::toUtf16(normalizePath);
    *ok = !(normalizePath.empty() || normalizePath.starts_with('/') || (wide.size() > 1 && wide[1] == u':'));
    for (const std::string& x : base::Text::split(normalizePath, '/'))
    {
        if (x == "..")
        {
            *ok = false;
        }
    }

    return base::Fs::cleanPath(normalizePath);
}

void Compiler::compileFileOp(const Line& l, const Words& toks, bool dead)
{
    const OpSpec* spec = OpTable::find("File");
    Parsed parsed = splitArgs(l, toks, *spec);

    if (!parsed.ok)
    {
        return;
    }

    if (parsed.pos.empty())
    {
        err(l, toks[0], "File needs at least one source");
        return;
    }

    PayloadFiles::Request req;
    req.recursive = parsed.flags.count("r") > 0;

    for (const Word& t : parsed.pos)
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

    if (const auto found = parsed.flags.find("x"); found != parsed.flags.end())
    {
        for (const std::string& e : found->second)
        {
            req.excludes.push_back(Strings::normalizePath(e));
        }
    }

    if (const auto found = parsed.flags.find("oname"); found != parsed.flags.end())
    {
        bool ok = false;

        req.oname = cleanRel(found->second.empty() ? std::string() : found->second[0], &ok);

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
    in.nofail = parsed.nofail;
    in.args = req.sources;
    base::Json::Array entries;

    std::string text;
    if (!payloadDir.empty() && !PayloadFiles::resolve(payloadDir, req, &entries, &text))
    {
        err(l, toks[0], text);
        return;
    }

    in.data = base::Json(std::move(entries));
    put(in, l);
}

std::optional<std::string> Compiler::braced(const std::string& s)
{
    if (s.size() < 4 || !s.starts_with("${") || s.back() != '}')
    {
        return std::nullopt;
    }

    const std::string part = s.substr(2, s.size() - 3);

    if (!std::all_of(part.begin(), part.end(), T::asciiLetter))
    {
        return std::nullopt;
    }

    return part;
}

void Compiler::handleLogic(const Line& l, const Words& toks)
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

    const std::string lower = base::Text::lower(*kw);
    if (lower == "if")
    {
        beginIf(l, toks);
    }
    else if (lower == "elseif")
    {
        elseIf(l, toks);
    }
    else if (lower == "else")
    {
        elseBranch(l);
    }
    else if (lower == "endif")
    {
        endBlock(l, Frame::If);
    }
    else if (lower == "while")
    {
        beginWhile(l, toks);
    }
    else if (lower == "endwhile")
    {
        endBlock(l, Frame::While);
    }
    else if (lower == "foreach")
    {
        beginForEach(l, toks);
    }
    else if (lower == "endforeach")
    {
        endBlock(l, Frame::ForEach);
    }
    else
    {
        err(l, toks[0], T::fmt("undefined constant ${%1}", { *kw }));
    }
}

std::optional<Cond> Compiler::parseCond(const Line& l, const Words& toks, std::size_t from)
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
        const auto term = parseAll(l, andGroup);

        if (!term)
        {
            return std::nullopt;
        }

        orTerms.push_back(*term);
    }

    return foldList("or", orTerms);
}

std::optional<Cond> Compiler::parseAll(const Line& l, const std::vector<Words>& atoms)
{
    std::vector<Cond> terms;

    for (const Words& atom : atoms)
    {
        const auto term = parseAtom(l, atom);

        if (!term)
        {
            return std::nullopt;
        }

        terms.push_back(*term);
    }

    return foldList("and", terms);
}

Cond Compiler::foldList(const char* kind, const std::vector<Cond>& terms)
{
    const bool isAnd = std::string_view(kind) == "and";
    base::Json::Array dyn;

    for (const Cond& term : terms)
    {
        if (term.constant && *term.constant != isAnd)
        {
            return { constJson(!isAnd), !isAnd }; // and: false wins; or: true wins
        }

        if (term.constant)
        {
            continue; // neutral element
        }

        dyn.push_back(term.json);
    }

    if (dyn.empty())
    {
        return { constJson(isAnd), isAnd };
    }

    if (dyn.size() == 1)
    {
        return { dyn[0], std::nullopt };
    }

    return { object({ { "k", kind }, { "c", base::Json(std::move(dyn)) } }), std::nullopt };
}

std::optional<Cond> Compiler::parseAtom(const Line& l, Words t)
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
    std::optional<Cond> cond = pred ? predicate(l, t, *pred) : comparison(l, t);

    if (!cond || !neg)
    {
        return cond;
    }

    if (cond->constant)
    {
        return Cond
        {
            constJson(!*cond->constant),
            !*cond->constant
        };
    }

    return Cond
    {
        object({ { "k", "not" }, { "c", cond->json } }),
        std::nullopt
    };
}

std::optional<Cond> Compiler::predicate(const Line& l, const Words& t, const std::string& n)
{
    static const std::map<std::string, std::string> kSystems =
    {
        {
            "IsWindows",
            "windows"
        },
        {
            "IsMacOS",
            "macos"
        },
        {
            "IsLinux",
            "linux"
        },
        {
            "IsHaiku",
            "haiku"
        },
        {
            "IsRiscOS",
            "riscos"
        }
    };

    if (const auto system = kSystems.find(n); system != kSystems.end())
    {
        if (t.size() != 1)
        {
            err(l, t[1], T::fmt("${%1} takes no argument", { n }));
            return std::nullopt;
        }

        const bool v = targetOs == system->second;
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

std::optional<Cond> Compiler::comparison(const Line& l, const Words& t)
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

    Cond cond
    {
        object({ { "k", "cmp" }, { "op", cmp }, { "a", t[0].text }, { "b", t[2].text } }),
        std::nullopt
    };

    if (Strings::hasVariables(t[0].text) || Strings::hasVariables(t[2].text))
    {
        return cond;
    }

    const std::string unescapeLiteral = Strings::unescapeLiteral(t[0].text).value_or(t[0].text);
    const std::string text = Strings::unescapeLiteral(t[2].text).value_or(t[2].text);

    if (!cmp.starts_with('V'))
    {
        const bool order = Strings::compareValues(cmp, unescapeLiteral, text);
        return Cond
        {
            constJson(order),
            order
        };
    }

    const auto order = Strings::compareVersions(cmp, unescapeLiteral, text);

    if (!order)
    {
        err(l, t[1], T::fmt("'%1' or '%2' is not a valid version", { unescapeLiteral, text }));
        return std::nullopt;
    }

    return Cond
    {
        constJson(*order),
        *order
    };
}

void Compiler::decide(Frame& f, const std::optional<Cond>& cond, const Line& l)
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

bool Compiler::nestingOk(const Line& l)
{
    if (frames.size() < kMaxNesting)
    {
        return true;
    }

    err(l, T::fmt("blocks nested deeper than %1", { T::num(kMaxNesting) }));
    return false;
}

void Compiler::beginIf(const Line& l, const Words& toks)
{
    if (!nestingOk(l))
    {
        return;
    }

    const auto cond = parseCond(l, toks, 1);
    Frame frame;
    frame.kind = Frame::If;
    frame.parentLive = live();
    frame.line = l.line;

    decide(frame, cond, l);
    frames.push_back(frame);
}

void Compiler::elseIf(const Line& l, const Words& toks)
{
    if (frames.empty() || frames.back().kind != Frame::If || frames.back().seenElse)
    {
        err(l, "${ElseIf} without ${If}");
        return;
    }

    const auto cond = parseCond(l, toks, 1);
    Frame& frame = frames.back();

    closeBranch(frame);
    frame.live = false;
    decide(frame, cond, l);
}

void Compiler::elseBranch(const Line& l)
{
    if (frames.empty() || frames.back().kind != Frame::If || frames.back().seenElse)
    {
        err(l, "${Else} without ${If}");
        return;
    }

    Frame& frame = frames.back();

    closeBranch(frame);
    frame.seenElse = true;
    frame.live = frame.parentLive && !frame.chainTaken;
}

void Compiler::closeBranch(Frame& f)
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

void Compiler::endBlock(const Line& l, Frame::Kind kind)
{
    if (frames.empty() || frames.back().kind != kind)
    {
        err(l, "unexpected block terminator (no matching opener)");
        return;
    }

    const Frame frame = frames.back();

    frames.pop_back();

    if (kind == Frame::If)
    {
        if (frame.jf >= 0)
        {
            patch(frame.jf, ip());
        }

        for (int j : frame.endJumps)
        {
            patch(j, ip());
        }

        return;
    }

    if (!frame.parentLive || !frame.live)
    {
        return;
    }

    if (kind == Frame::ForEach)
    {
        Instr inc = instr("IntOp");
        inc.args = { frame.var, "$" + frame.var, "+", "1" };

        emit(inc, l);
    }

    emit(instr("__jmp", frame.loopTop), l);

    if (frame.jf >= 0)
    {
        patch(frame.jf, ip());
    }
}

void Compiler::beginWhile(const Line& l, const Words& toks)
{
    if (!nestingOk(l))
    {
        return;
    }

    const auto cond = parseCond(l, toks, 1);
    Frame frame;
    frame.kind = Frame::While;
    frame.parentLive = live();
    frame.line = l.line;
    frame.loopTop = ip();

    decide(frame, cond, l);
    frames.push_back(frame);
}

void Compiler::beginForEach(const Line& l, const Words& toks)
{
    if (!nestingOk(l))
    {
        return;
    }

    Frame frame;
    frame.kind = Frame::ForEach;
    frame.parentLive = live();
    frame.line = l.line;
    bool ok = toks.size() == 4;

    if (!ok)
    {
        err(l, "${ForEach} expects: ${ForEach} $var from to");
    }
    else
    {
        const std::string upper = toks[1].text.starts_with('$') ? T::upper(toks[1].text.substr(1)) : std::string();
        if (!toks[1].text.starts_with('$') || !varKnown(upper) || Names::readOnly(upper))
        {
            err(l, toks[1], "first argument must be a writable variable");
            ok = false;
        }

        ok = checkString(l, toks[2], toks[2].text) && ok;
        ok = checkString(l, toks[3], toks[3].text) && ok;
    }

    if (!ok || !frame.parentLive)
    {
        frame.live = false;
        frames.push_back(frame);
        return;
    }

    frame.var = T::upper(toks[1].text.substr(1));

    Instr init = instr("StrCpy");
    init.args = { frame.var, toks[2].text };

    emit(init, l);
    frame.loopTop = ip();
    frame.jf = emit(
        jumpIfFalse(object({ { "k", "cmp" }, { "op", "<=" }, { "a", "$" + frame.var }, { "b", toks[3].text } })), l);
    frame.live = true;
    frames.push_back(frame);
}

bool isBuiltinVariable(const std::string& u)
{
    return Names::builtin(u) || Names::isRegister(u);
}

bool isReadOnlyVariable(const std::string& u)
{
    return Names::readOnly(u);
}

CompileResult compileSource(const std::string& name, std::string_view source, const CompileOptions& given)
{
    const CorpusTap tap(given);
    const CompileOptions& options = tap.options();
    PreprocessOptions po;
    po.defines = options.defines;
    po.defines["OS"] = options.target.os;
    po.defines["ARCH"] = options.target.arch;
    po.includeRoot = options.includeRoot;
    po.readFile = options.readFile;
    Compiler compiler(options, Preprocessor::run(name, source, po));
    CompileResult result = compiler.run();

    tap.record(name, source, given, result);
    return result;
}

CompileResult compileFile(const std::string& path, const CompileOptions& o)
{
    const auto text = base::Fs::readFile(path, 4 * 1024 * 1024);

    if (!text)
    {
        CompileResult result;
        Diagnostic diagnostic;
        diagnostic.file = path;
        diagnostic.line = 1;
        diagnostic.message = "cannot read script (missing or larger than 4 MiB)";

        result.diagnostics.push_back(diagnostic);
        return result;
    }

    const std::string absolute = base::Fs::absolutePath(path);
    CompileOptions opts = o;

    if (opts.includeRoot.empty())
    {
        opts.includeRoot = absolute.substr(0, absolute.rfind('/') == 0 ? 1 : absolute.rfind('/'));
    }

    return compileSource(absolute, *text, opts);
}

void Compiler::addNew(const std::vector<Diagnostic>& found, std::set<std::string>* seen, std::vector<Diagnostic>* all)
{
    for (const Diagnostic& diagnostic : found)
    {
        if (seen->insert(diagnostic.toString()).second)
        {
            all->push_back(diagnostic);
        }
    }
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

        Compiler::addNew(compileSource(name, source, o).diagnostics, &seen, &all);
    }

    return all;
}

std::vector<Diagnostic> lintFile(const std::string& path, const CompileOptions& o)
{
    std::vector<Diagnostic> all;

    std::set<std::string> seen;
    for (const char* os : { "windows", "macos", "linux", "haiku" })
    {
        CompileOptions options = o;

        options.target = Target
        {
            os,
            "x64"
        };

        Compiler::addNew(compileFile(path, options).diagnostics, &seen, &all);
    }

    return all;
}

} // namespace updraft::uds
