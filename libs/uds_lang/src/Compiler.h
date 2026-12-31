// +--------------------------------------------------------------------------------------------------+
// | File:        Compiler.h                                                                          |
// | Description: Turns preprocessed script lines into a program, collecting errors and bounding size |
// |              and nesting.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Cond.h"
#include "Line.h"
#include "Names.h"
#include "ScriptText.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/CompileResult.h"
#include "updraft/uds/OpSpec.h"
#include "updraft/uds/PreprocessResult.h"
#include "updraft/uds/SourceLine.h"
#include "Word.h"

#include <cstdlib>
#include <map>
#include <set>

namespace updraft::uds
{

class Compiler
{
    using T = ScriptText;
    using Words = std::vector<Word>;
    static constexpr int kMaxInstructions = 1000000;
    static constexpr int kMaxNesting = 64;
    static Words tokenize(const std::string& line, std::string* error = nullptr);

    static base::Json object(std::initializer_list<std::pair<const char*, base::Json>> entries);

    static base::Json constJson(bool v) { return object({ { "k", "const" }, { "v", v } }); }

public:
    // Adds to `all` those of `found` that no other target had, too.
    static void addNew(const std::vector<Diagnostic>& found, std::set<std::string>* seen, std::vector<Diagnostic>* all);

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

    CompileResult run();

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
        std::string func;
        std::string page;
        int file;
        int line;
        int col;
    };

    std::vector<ValidatorUse> validators; // checked in finish(): the function bodies must exist by then

    struct SectionUndoUse
    {
        std::string name;
        int file;
        int line;
        int col;
    };

    std::vector<SectionUndoUse> sectionUndoFns;
    std::string dirGeneric;
    std::string dirSpecific;
    int activationFile = 0;
    int activationLine = 0;

    struct Frame
    {
        enum Kind
        {
            If,
            While,
            ForEach
        } kind = If;

        bool parentLive = true;
        bool live = true;
        bool chainTaken = false;
        bool seenElse = false;
        int jf = -1;
        std::vector<int> endJumps;
        int loopTop = -1;
        std::string var;
        int line = 0;
    };

    std::vector<Frame> frames;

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

    // $APPDIR needs a runtime that knows it, so any script that mentions it is format 3 (an older setup refuses it up
    // front)
    mutable bool usesAppDir = false;

    bool varKnown(const std::string& u) const
    {
        if (u == "APPDIR")
        {
            usesAppDir = true;
        }

        return Names::builtin(u) || Names::isRegister(u) || varSet.count(u) > 0;
    }

    bool checkString(const Line& l, const Word& t, const std::string& s);

    int put(Instr i, const Line& l);

    void patch(int idx, int target)
    {
        if (idx >= 0 && idx < ip())
        {
            cur[std::size_t(idx)].target = target;
        }
    }

    static Instr instr(const char* name, int target = -1)
    {
        Instr currentInstr;
        currentInstr.op = name;
        currentInstr.target = target;

        return currentInstr;
    }

    // pre-scan: function names and Var declarations

    void prescan();

    void declareFunction(const Line& l, const Word& n);

    void declareVar(const Line& l, const Word& w, const char* invalid);

    void declareVars(const Line& l, const Words& words);

    void closeBlock(const Line* l);

    void resolveLabels();

    void finish();

    void checkRequiredSection(const RequirementIR& r);
    void checkSectionUndo(const SectionUndoUse& u);

    // Requires os "windows>=10.0.19041" ["macos>=12"]...       any of them
    // Requires desktop
    // Requires diskspace 500MB [/dir "$INSTDIR"]
    // Requires memory 4GB
    // Requires runtime NAME ["version"] [/installer "payload/path"] [/args "..."] [/detect "cmd"]
    // Requires command "name[>=version]" [/detect "cmd"]
    // Requires check Function                                 read-only, like a page's /validate

    void requiresDirective(const Line& l, const Words& t);

    using TakeFlag = std::function<bool(const Word& flag, const std::string& name, const Word& value)>;
    bool flagsWithValues(const Line& l, const Words& t, std::size_t from, std::vector<std::string>* pos,
                         const TakeFlag& take);
    bool requiresFlags(const Line& l, const Words& t, RequirementIR* r, std::vector<std::string>* pos);

    bool requiresOs(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r);

    bool requiresDesktop(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r);

    bool requiresDiskSpace(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r);

    bool requiresMemory(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r)
    {
        return requiredBytes(l, pos, r);
    }

    bool requiredBytes(const Line& l, const std::vector<std::string>& pos, RequirementIR* r);

    bool requiresRuntime(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r);

    // Absolute here, as QDir judged it: '/', a Qt resource path (":x"), and on Windows a drive ("c:/x", "c:x"), which
    // a path joined onto the payload folder would replace.
    static bool outsidePayload(const std::string& clean);

    bool payloadInstaller(const Line& l, RequirementIR* r);

    bool requiresCommand(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r);

    bool requiresCheck(const Line& l, const Words& t, const std::vector<std::string>& pos, RequirementIR* r);

    // Activation "url" /page id /key VAR [/out "A|B"] [/timeout s] [/offline allow|deny] [/deactivate auto|URL]
    // URLs are read with base::Url (ASCII, RFC 3986) and written back in its form.

    void activationDirective(const Line& l, const Words& t);

    bool activationFlags(const Line& l, const Words& t, ActivationIR* a, std::vector<std::string>* pos);
    enum class FlagResult
    {
        Ok,
        Bad,
        Unknown
    }; // Bad: reported here; Unknown: reported by the caller

    FlagResult activationFlag(const Line& l, const std::string& fl, const Word& v, ActivationIR* a);

    static bool allowedUrl(const std::string& text);

    // ".../v1/activate" -> ".../v1/deactivate", query and fragment kept
    bool deactivateAuto(const Line& l, const std::string& activateUrl, ActivationIR* a);

    void checkActivation();

    // A validate function runs before anything is journaled, so it may only read and compare: no op that changes the
    // system (nothing could undo it), no MessageBox (the wizard calls it on the GUI thread), no Quit.
    void checkValidator(const ValidatorUse& use);

    // The first command of a function, or of one it calls, that does more than read and compare; null: there is none.
    const Instr* firstForbidden(int function) const;

    // The same in one function's own code; notes the functions it calls that were not seen yet.
    static const Instr* firstForbidden(const std::vector<Instr>& code, std::set<int>* seen, std::vector<int>* todo);

    static bool onlyReads(const Instr& in);

    void handle(const Line& l);

    // "name:" alone on a line
    bool labelDefinition(const Line& l, const Words& toks);

    // "Cmd.windows" -> "Cmd" for windows; the suffix compares ignoring case and is counted in UTF-16 units
    static std::string platformSuffix(std::string* cmd);

    void handleCommand(const Line& l, const Words& toks);

    // Goto, Call, Return, Quit, Abort
    bool controlCommand(const Line& l, const Words& toks, const std::string& cmd, const std::string& lc);

    void validateOnly(const Line& l, const Words& toks, const std::string& lc);

    using HeaderHandler = void (Compiler::*)(const Line&, Words&, const std::string& lc, const std::string& suffixOs);

    static const std::map<std::string, HeaderHandler>& headerHandlers();

    void header(const Line& l, Words t, const std::string& lc, const std::string& suffixOs);

    bool need(const Line& l, const Words& t, std::size_t n);

    void headerProduct(const Line& l, Words& t, const std::string&, const std::string&);

    void headerName(const Line& l, Words& t, const std::string&, const std::string&)
    {
        if (need(l, t, 1))
        {
            prog.name = t[1].text;
        }
    }

    void headerVersion(const Line& l, Words& t, const std::string&, const std::string&);

    void headerInstallDir(const Line& l, Words& t, const std::string&, const std::string& suffixOs);

    void headerExecLevel(const Line& l, Words& t, const std::string&, const std::string&);

    // WizardIcon|WizardImage "path/in/payload.png": the publisher's art for the setup wizard
    void headerWizardArt(const Line& l, Words& t, const std::string& lc, const std::string& suffixOs);

    // MacBundleId "com.acme.studio": what `updraftctl macapp` names the setup app (reverse DNS)
    void headerBundleId(const Line& l, Words& t, const std::string&, const std::string&);

    // WizardColor "#RRGGBB": the accent for buttons, progress and the default art
    void headerColor(const Line& l, Words& t, const std::string&, const std::string& suffixOs);

    void headerActivation(const Line& l, Words& t, const std::string&, const std::string&)
    {
        activationDirective(l, t);
    }

    void headerRequires(const Line& l, Words& t, const std::string&, const std::string&) { requiresDirective(l, t); }

    void headerVar(const Line&, Words&, const std::string&, const std::string&) {} // declared during prescan

    // LangString NAME lang "text" [lang "text"]...   (the name was declared as a variable by the prescan)
    void headerLangString(const Line& l, Words& t, const std::string&, const std::string&);

    void headerPageEnd(const Line& l, Words&, const std::string&, const std::string&);

    void headerField(const Line& l, Words& t, const std::string&, const std::string&);

    void headerPage(const Line& l, Words& t, const std::string&, const std::string& suffixOs);

    // Page custom "id" ["Title"] [/validate Function]
    void beginCustomPage(const Line& l, Words& t, const std::string& suffixOs);

    // Field <kind> VAR "label" ["default"] [/required] [/pattern "re"] [/options "a|b|c"] [/if CHECKVAR]
    void customField(const Line& l, const Words& t);

    // Kind and variable, its texts, and what fits only some kinds. False: it was reported.
    bool fieldVariable(const Line& l, const Words& pos, FieldIR* field);

    bool fieldTexts(const Line& l, const Words& pos, FieldIR* field);

    bool fieldChoices(const Line& l, const Words& pos, FieldIR* field);

    bool fieldFlags(const Line& l, const Words& t, FieldIR* field, Words* pos);

    bool fieldCondition(const Line& l, const Word& word, FieldIR* field);

    bool fieldPattern(const Line& l, const Word& word, FieldIR* field);

    void beginSection(const Line& l, const Words& t);

    void endSection(const Line& l);

    void beginFunction(const Line& l, const Words& t);

    void endFunction(const Line& l);

    void openBlock(BlockKind kind, const Line& l)
    {
        blockKind = kind;
        blockLine = l.line;
        blockFile = l.file;
        cur.clear();
    }

    struct Parsed
    {
        Words pos;
        std::map<std::string, std::vector<std::string>> flags;
        bool nofail = false;
        bool ok = true;
    };

    // "/name" or "/name=value" (name: a letter, then letters, digits, '_' and '-')
    static bool flagWord(const std::string& s, std::string* name, std::optional<std::string>* value);

    Parsed splitArgs(const Line& l, const Words& t, const OpSpec& spec);

    // False: the word at `i` is no flag of this command. Moves `i` on to the flag's value.
    bool takeFlag(const Line& l, const Words& t, const OpSpec& spec, std::size_t* i, Parsed* parsed);

    std::string arityText(const OpSpec& spec) const;

    void compileOp(const Line& l, const Words& toks, const std::string& lc, bool liveCmd);

    bool argumentsFit(const Line& l, const Word& command, const OpSpec& spec, const Parsed& parsed);

    bool checkFlagValues(const Line& l, const Word& command, const Parsed& parsed);

    bool opArgument(const Line& l, const OpSpec& spec, int i, const Word& t, Instr* in);

    bool validateMessageBox(const Line& l, const Word& t, const Instr& in);

    // A payload-relative path, cleaned; *ok is false for an absolute one (a drive letter is the second UTF-16 unit) or
    // one that climbs with "..".

    static std::string cleanRel(const std::string& s, bool* ok);

    void compileFileOp(const Line& l, const Words& toks, bool dead = false);

    // "${Name}" -> "Name" (letters only)

    static std::optional<std::string> braced(const std::string& s);

    void handleLogic(const Line& l, const Words& toks);

    std::optional<Cond> parseCond(const Line& l, const Words& toks, std::size_t from);

    std::optional<Cond> parseAll(const Line& l, const std::vector<Words>& atoms); // joined by &&

    static Cond foldList(const char* kind, const std::vector<Cond>& terms);

    std::optional<Cond> parseAtom(const Line& l, Words t);

    std::optional<Cond> predicate(const Line& l, const Words& t, const std::string& n);

    // value OP value; folded to a constant when both sides are literal
    std::optional<Cond> comparison(const Line& l, const Words& t);

    // sets frame.live and emits the conditional jump
    void decide(Frame& f, const std::optional<Cond>& cond, const Line& l);

    static Instr jumpIfFalse(base::Json cond)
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

    bool nestingOk(const Line& l);

    void beginIf(const Line& l, const Words& toks);

    void elseIf(const Line& l, const Words& toks);

    void elseBranch(const Line& l);

    // at the end of an If branch: jump over the remaining branches and point the failed test here
    void closeBranch(Frame& f);

    void endBlock(const Line& l, Frame::Kind kind);

    void beginWhile(const Line& l, const Words& toks);

    void beginForEach(const Line& l, const Words& toks);
};

} // namespace updraft::uds
