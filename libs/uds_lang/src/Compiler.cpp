#include "updraft/uds/Compiler.h"
#include "CorpusRecorder.h"
#include "updraft/core/Version.h"
#include "updraft/uds/Lexer.h"
#include "updraft/uds/OpTable.h"
#include "updraft/uds/Preprocessor.h"
#include "updraft/uds/QtStrings.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QDir>
#include <map>
#include <memory>
#include <QJsonDocument>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include "updraft/base/Fs.h"
#include "updraft/core/QtJson.h"
#include "updraft/base/Regex.h"

#include <QRegularExpression>
#include <QUrl>
#include <QSet>
#include <algorithm>
#include <limits>
#include <set>

namespace updraft::uds {

using updraft::Version;

namespace {
constexpr int kMaxInstructions = 1000000;
constexpr int kMaxNesting = 64;

// The compiler still works on Qt text: these carry the std lexer and preprocessor output across.
struct Word {
    QString text;
    bool startsQuoted = false;
    int col = 1;
};
struct Line {
    QString text;
    int file = 0;
    int line = 0;
    int colOffset = 0;
};
QList<Word> tokenize(const QString &line, QString *error = nullptr)
{
    std::string why;
    QList<Word> out;
    for (const Token &t : Lexer::tokenize(line.toStdString(), &why)) out.append({QString::fromStdString(t.text), t.startsQuoted, t.col});
    if (error && !why.empty()) *error = QString::fromStdString(why);
    return out;
}

const QSet<QString> &builtins()
{
    static const QSet<QString> s = {"INSTDIR", "OUTDIR", "TEMP", "HOME", "PROGRAMFILES", "PROGRAMFILES64", "APPDATA",
                                    "LOCALAPPDATA", "DESKTOP", "SMPROGRAMS", "PROGRAMDATA", "APPDIR", "ACTIVATION", "EXEDIR", "PREV_VERSION", "INSTALL_MODE",
                                    "NAME", "VERSION", "PRODUCT", "LASTERROR"};
    return s;
}
const QSet<QString> &readOnly()
{
    static const QSet<QString> s = {"PREV_VERSION", "INSTALL_MODE", "NAME", "VERSION", "PRODUCT", "EXEDIR"};
    return s;
}
bool isRegister(const QString &u)
{
    static const QRegularExpression re(QStringLiteral("^(R?[0-9])$"));
    return re.match(u).hasMatch();
}

const QStringList kCallbacks = {".onInit", ".onInstSuccess", ".onInstFailed", ".onUpgrade", ".onDowngrade", ".onModifySuccess",
                                "un.onInit", "un.onUninstall", "un.onUninstSuccess"};
const QStringList kPages = {"welcome", "license", "directory", "components", "instfiles", "finish", "custom"};

struct Cond {
    QJsonObject json;
    std::optional<bool> constant;
};

QJsonObject constJson(bool v) { return QJsonObject{{"k", "const"}, {"v", v}}; }

// The options as the compiler body reads them, in Qt types until the body is ported.
struct QtOptions {
    struct {
        QString os, arch;
        QString id() const { return os + u'-' + arch; }
    } target;
    QString payloadDir;
    explicit QtOptions(const CompileOptions &o)
        : target{QString::fromStdString(o.target.os), QString::fromStdString(o.target.arch)}, payloadDir(QString::fromStdString(o.payloadDir)) {}
};

// Requirement and activation as the directive handlers build them, in Qt types until the body is ported.
struct QtRequirement {
    QString kind;
    QStringList args;
    QString dir, installer, installerArgs, detect;
    int file = -1, line = 0;
    static std::vector<std::string> u8(const QStringList &l)
    {
        std::vector<std::string> v;
        for (const QString &s : l) v.push_back(s.toStdString());
        return v;
    }
    RequirementIR toStd() const
    {
        return {kind.toStdString(), u8(args), dir.toStdString(), installer.toStdString(), installerArgs.toStdString(), detect.toStdString(), file, line};
    }
};

// Instructions and sections as the compiler builds them, in Qt types until the body is ported.
struct QtInstr {
    QString op;
    QStringList args;
    QMap<QString, QStringList> flags;
    QJsonValue data;
    int target = -1;
    int line = 0;
    int file = 0;
    bool nofail = false;
    Instr toStd() const
    {
        Instr i;
        i.op = op.toStdString();
        for (const QString &a : args) i.args.push_back(a.toStdString());
        for (auto it = flags.cbegin(); it != flags.cend(); ++it) {
            auto &v = i.flags[it.key().toStdString()];
            for (const QString &x : it.value()) v.push_back(x.toStdString());
        }
        i.data = QtJson::fromQt(data);
        i.target = target;
        i.line = line;
        i.file = file;
        i.nofail = nofail;
        return i;
    }
    static std::vector<Instr> toStd(const QList<QtInstr> &code)
    {
        std::vector<Instr> out;
        out.reserve(code.size());
        for (const QtInstr &i : code) out.push_back(i.toStd());
        return out;
    }
};

struct QtSection {
    QString name, id;
    bool optional = false;
    bool required = false;
    QList<QtInstr> code;
    SectionIR toStd() const { return {name.toStdString(), id.toStdString(), optional, required, QtInstr::toStd(code)}; }
};

struct QtField {
    QString kind, var, label, def, pattern;
    QStringList options;
    bool required = false;
    QString showIf;
    FieldIR toStd() const
    {
        return {kind.toStdString(), var.toStdString(), label.toStdString(), def.toStdString(), pattern.toStdString(), QtRequirement::u8(options), required, showIf.toStdString()};
    }
};

struct QtPage {
    QString type;
    QStringList args;
    QString id, title;
    QList<QtField> fields;
    QString validate;
    PageIR toStd() const
    {
        PageIR p{type.toStdString(), QtRequirement::u8(args), id.toStdString(), title.toStdString(), {}, validate.toStdString()};
        for (const QtField &f : fields) p.fields.push_back(f.toStd());
        return p;
    }
};

struct QtActivation {
    QString url, page, keyVar;
    QStringList outVars;
    QString publicKey;
    int timeoutSec = 20;
    bool offlineAllowed = false;
    QString deactivateUrl;
    bool enabled() const { return !url.isEmpty(); }
    ActivationIR toStd() const
    {
        return {url.toStdString(), page.toStdString(), keyVar.toStdString(), QtRequirement::u8(outVars), publicKey.toStdString(), timeoutSec, offlineAllowed, deactivateUrl.toStdString()};
    }
};

class Compiler {
public:
    Compiler(const CompileOptions &o, PreprocessResult pp) : opts(o), pp(std::move(pp))
    {
        for (const SourceLine &l : this->pp.lines) lines.append({QString::fromStdString(l.text), l.file, l.line, l.colOffset});
    }

    CompileResult run()
    {
        diags = QList<Diagnostic>(pp.diagnostics.begin(), pp.diagnostics.end());
        prog.target = opts.target.id().toStdString();
        for (const auto &f : pp.files) sources << QString::fromStdString(f.name);
        if (sources.isEmpty()) sources << QString();
        prescan();
        for (const Line &l : lines) {
            if (stop) break;
            handle(l);
        }
        finish();
        for (const QString &v : vars) prog.vars.push_back(v.toStdString());
        for (const QString &s : sources) prog.sources.push_back(s.toStdString());
        for (auto it = langStrings.cbegin(); it != langStrings.cend(); ++it)
            for (auto l = it->cbegin(); l != it->cend(); ++l) prog.langStrings[it.key().toStdString()][l.key().toStdString()] = l->toStdString();
        CompileResult r;
        r.diagnostics.assign(diags.begin(), diags.end());
        if (!hasErrors(diags)) r.program = prog;
        return r;
    }

private:
    const QtOptions opts;
    PreprocessResult pp;
    QList<Line> lines;
    Program prog;
    QList<Diagnostic> diags;
    bool stop = false;
    int instrCount = 0;

    // current block
    enum class BlockKind { None, Section, Function } blockKind = BlockKind::None;
    int blockLine = 0;
    int blockFile = 0;
    QList<QtInstr> cur;
    QString curName;
    // prog.vars, sources and langStrings as the compiler builds and checks them; copied into prog at the end
    QStringList vars, sources;
    QMap<QString, QMap<QString, QString>> langStrings;
    QtSection curSection;
    QList<QtSection> sections;            // prog.sections as the checks read them
    QList<QList<QtInstr>> functionCode;   // prog.functions' code, by index
    int curFunction = -1;
    QMap<QString, int> labels;
    struct Fixup { int instr; int arg; QString label; int line; int file; int col; };
    QList<Fixup> fixups;
    QSet<QString> sectionIds;
    QtPage curPage;                // the `Page custom` being filled by Field lines
    QList<QtPage> pages;           // prog.pages as the checks read them
    bool inCustomPage = false;
    bool pageSkipped = false;      // Page.<os> custom for another OS: fields are parsed and dropped
    QSet<QString> pageIds;
    struct ValidatorUse { QString func, page; int file, line, col; };
    QList<ValidatorUse> validators;   // checked in finish(): the function bodies must exist by then
    struct SectionUndoUse { QString name; int file, line, col; };
    QList<SectionUndoUse> sectionUndoFns;
    QString dirGeneric, dirSpecific;

    struct Frame {
        enum Kind { If, While, ForEach } kind = If;
        bool parentLive = true, live = true, chainTaken = false, seenElse = false;
        int jf = -1;
        QList<int> endJumps;
        int loopTop = -1;
        QString var;
        int line = 0;
    };
    QList<Frame> frames;

    // ---------- helpers ----------
    bool live() const { return frames.isEmpty() ? true : frames.last().live; }
    int ip() const { return int(cur.size()); }

    Diagnostic make(int file, int line, int col, Diagnostic::Severity sev, const QString &msg) const { return pp.make(file, line, col, sev, msg.toStdString()); }
    void diag(const Line &l, int col, const QString &msg, Diagnostic::Severity sev = Diagnostic::Severity::Error)
    {
        diags << make(l.file, l.line, col + l.colOffset, sev, msg);
    }
    void err(const Line &l, const Word &t, const QString &msg) { diag(l, t.col, msg); }
    void err(const Line &l, const QString &msg) { diag(l, 1, msg); }

    // $APPDIR needs a runtime that knows it, so any script that mentions it is format 3 (an older setup refuses it up front)
    mutable bool usesAppDir = false;
    bool varKnown(const QString &u) const
    {
        if (u == u"APPDIR") usesAppDir = true;
        return builtins().contains(u) || isRegister(u) || vars.contains(u);
    }

    bool checkString(const Line &l, const Word &t, const QString &s)
    {
        QString e;
        if (!validateInterpolation(s, [&](const QString &n) { return varKnown(n); }, &e)) {
            err(l, t, e);
            return false;
        }
        return true;
    }

    int put(QtInstr i, const Line &l)
    {
        if (!live()) return -1;
        if (++instrCount > kMaxInstructions) {
            err(l, QStringLiteral("script compiles to more than %1 instructions").arg(kMaxInstructions));
            stop = true;
            return -1;
        }
        i.line = l.line;
        i.file = l.file;
        cur.append(std::move(i));
        return ip() - 1;
    }
    void patch(int idx, int target)
    {
        if (idx >= 0 && idx < cur.size()) cur[idx].target = target;
    }

    // ---------- pre-scan: function names and Var declarations ----------
    void prescan()
    {
        for (const Line &l : lines) {
            const QList<Word> t = tokenize(l.text);
            if (t.isEmpty()) continue;
            const QString c = t[0].text.toLower();
            if (c == u"function" && t.size() >= 2) {
                const QString n = t[1].text;
                if (prog.functionIndex((n).toStdString()) >= 0)
                    err(l, t[1], QStringLiteral("function '%1' is defined twice").arg(n));
                else
                {
                    prog.functions.push_back({n.toStdString(), {}});
                    functionCode << QList<QtInstr>();
                }
            } else if (c == u"langstring" && t.size() >= 2) {
                const QString u = t[1].text.toUpper();
                static const QRegularExpression ok(QStringLiteral("^[A-Z_][A-Z0-9_]*$"));
                if (!ok.match(u).hasMatch()) err(l, t[1], QStringLiteral("invalid LangString name '%1'").arg(t[1].text));
                else if (builtins().contains(u) || isRegister(u)) err(l, t[1], QStringLiteral("'%1' is a built-in variable").arg(t[1].text));
                else if (!vars.contains(u)) vars << u;
            } else if (c == u"var") {
                for (int i = 1; i < t.size(); ++i) {
                    if (t[i].text.compare(u"/GLOBAL", Qt::CaseInsensitive) == 0) continue;
                    const QString u = t[i].text.toUpper();
                    static const QRegularExpression ok(QStringLiteral("^[A-Z_][A-Z0-9_]*$"));
                    if (!ok.match(u).hasMatch())
                        err(l, t[i], QStringLiteral("invalid variable name '%1'").arg(t[i].text));
                    else if (builtins().contains(u) || isRegister(u))
                        err(l, t[i], QStringLiteral("'%1' is a built-in variable").arg(t[i].text));
                    else if (!vars.contains(u))
                        vars << u;
                }
            }
        }
    }

    // ---------- block management ----------
    void closeBlock(const Line *l)
    {
        if (!frames.isEmpty()) {
            diag(lines.isEmpty() ? Line{} : (l ? *l : lines.last()), 1,
                 QStringLiteral("unclosed ${%1} (opened at line %2)")
                     .arg(frames.last().kind == Frame::If ? "If" : frames.last().kind == Frame::While ? "While" : "ForEach")
                     .arg(frames.last().line));
            frames.clear();
        }
        // resolve labels
        for (const Fixup &f : fixups) {
            const auto it = labels.constFind(f.label.toLower());
            if (it == labels.cend()) {
                diags << make(f.file, f.line, f.col, Diagnostic::Severity::Error,
                                 QStringLiteral("undefined label '%1'").arg(f.label));
                continue;
            }
            if (f.arg < 0) cur[f.instr].target = *it;
            else cur[f.instr].args[f.arg] = QString::number(*it);
        }
        if (blockKind == BlockKind::Section) {
            curSection.code = cur;
            sections << curSection;
            prog.sections.push_back(curSection.toStd());
        } else if (blockKind == BlockKind::Function && curFunction >= 0) {
            functionCode[curFunction] = cur;
            prog.functions[curFunction].code = QtInstr::toStd(cur);
        }
        blockKind = BlockKind::None;
        cur.clear();
        labels.clear();
        fixups.clear();
    }

    void finish()
    {
        if (usesAppDir) prog.minFormat = std::max(prog.minFormat, 3);
        if (inCustomPage) {
            diags << make(lines.isEmpty() ? 0 : lines.last().file, lines.isEmpty() ? 0 : lines.last().line, 1,
                             Diagnostic::Severity::Error, QStringLiteral("Page custom '%1' without PageEnd").arg(curPage.id));
            inCustomPage = false;
        }
        if (blockKind != BlockKind::None) {
            diags << make(blockFile, blockLine, 1, Diagnostic::Severity::Error,
                             blockKind == BlockKind::Section ? QStringLiteral("Section without SectionEnd")
                                                             : QStringLiteral("Function without FunctionEnd"));
            closeBlock(nullptr);
        }
        prog.installDir = (dirSpecific.isEmpty() ? dirGeneric : dirSpecific).toStdString();
        for (const ValidatorUse &v : validators) checkValidator(v);
        for (const SectionUndoUse &u : sectionUndoFns) {
            const QString id = u.name.mid(3);
            const bool found = std::any_of(sections.cbegin(), sections.cend(), [&](const QtSection &s) {
                return s.id.compare(id, Qt::CaseInsensitive) == 0 || (s.id.isEmpty() && s.name.compare(id, Qt::CaseInsensitive) == 0);
            });
            if (!found) diags << make(u.file, u.line, u.col, Diagnostic::Severity::Error,
                                         QStringLiteral("unknown callback '%1' (un.<section id> needs a section with that id)").arg(u.name));
        }
        checkActivation();
    }

    // Requires os "windows>=10.0.19041" ["macos>=12"]...       any of them
    // Requires diskspace 500MB [/dir "$INSTDIR"]
    // Requires runtime NAME ["version"] [/installer "payload/path"] [/args "..."] [/detect "cmd"]
    // Requires command "name[>=version]" [/detect "cmd"]
    // Requires check Function                                 read-only, like a page's /validate
    void requiresDirective(const Line &l, const QList<Word> &t)
    {
        static const QStringList knownRuntimes = {"vcredist-x64", "vcredist-x86", "vcredist-arm64", "dotnet", "dotnet-desktop", "aspnetcore"};
        if (t.size() < 3) { err(l, QStringLiteral("expected: Requires os|diskspace|runtime|command|check ...")); return; }
        QtRequirement r;
        r.kind = t[1].text.toLower();
        r.file = l.file;
        r.line = l.line;
        QStringList pos;
        for (int i = 2; i < t.size(); ++i) {
            if (t[i].startsQuoted || !t[i].text.startsWith(u'/')) { pos << t[i].text; continue; }
            const QString fl = t[i].text.toLower();
            if (i + 1 >= t.size()) { err(l, t[i], QStringLiteral("%1 needs a value").arg(t[i].text)); return; }
            const Word &v = t[++i];
            if (fl == u"/dir" && r.kind == u"diskspace") r.dir = v.text;
            else if (fl == u"/installer" && r.kind == u"runtime") r.installer = v.text;
            else if (fl == u"/args" && r.kind == u"runtime") r.installerArgs = v.text;
            else if (fl == u"/detect" && (r.kind == u"runtime" || r.kind == u"command")) r.detect = v.text;
            else { err(l, t[i - 1], QStringLiteral("Requires %1 has no flag %2").arg(r.kind, t[i - 1].text)); return; }
            if (fl != u"/dir" && fl != u"/args" && hasVariables(v.text)) { err(l, v, QStringLiteral("Requires %1 must be literal").arg(fl)); return; }
        }
        for (const QString &p : pos)
            if (hasVariables(p)) { err(l, QStringLiteral("Requires values must be literal")); return; }
        static const QRegularExpression version(QStringLiteral("^\\d+(\\.\\d+)*$"));
        static const QRegularExpression osRe(QStringLiteral("^(windows|macos|linux)(>=(\\d+(\\.\\d+)*))?$"), QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression sizeRe(QStringLiteral("^(\\d+(?:\\.\\d+)?)\\s*(B|KB|MB|GB|TB)?$"), QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression cmdRe(QStringLiteral("^([A-Za-z0-9_.+-]+)(>=(\\d+(\\.\\d+)*))?$"));
        if (r.kind == u"os") {
            for (const QString &p : pos)
                if (!osRe.match(p).hasMatch()) { err(l, QStringLiteral("Requires os takes \"windows\", \"macos\" or \"linux\", optionally with >=VERSION (got '%1')").arg(p)); return; }
            r.args = pos;
        } else if (r.kind == u"diskspace") {
            const auto m = pos.size() == 1 ? sizeRe.match(pos[0]) : QRegularExpressionMatch();
            if (!m.hasMatch()) { err(l, QStringLiteral("Requires diskspace takes one size such as 500MB")); return; }
            const QString unit = m.captured(2).toUpper();
            const double mult = unit == u"TB" ? 1e12 : unit == u"GB" ? 1e9 : unit == u"MB" ? 1e6 : unit == u"KB" ? 1e3 : 1;
            const double bytes = m.captured(1).toDouble() * mult;   // saturates, as the conversion did on arm64
            r.args = {QString::number(bytes >= 9223372036854775808.0 ? std::numeric_limits<qint64>::max() : qint64(bytes))};
            if (r.dir.isEmpty()) r.dir = QStringLiteral("$INSTDIR");
        } else if (r.kind == u"runtime") {
            if (pos.isEmpty() || pos.size() > 2) { err(l, QStringLiteral("expected: Requires runtime NAME [\"version\"] [/installer FILE] [/args \"...\"] [/detect \"cmd\"]")); return; }
            if (pos.size() == 2 && !version.match(pos[1]).hasMatch()) { err(l, QStringLiteral("Requires runtime: '%1' is not a version").arg(pos[1])); return; }
            if (!knownRuntimes.contains(pos[0].toLower()) && r.detect.isEmpty()) {
                err(l, QStringLiteral("Requires runtime %1: unknown runtime; give /detect \"command\" (known: %2)").arg(pos[0], knownRuntimes.join(u", ")));
                return;
            }
            if (!r.installer.isEmpty()) {
                const QString clean = QDir::cleanPath(r.installer);
                if (QDir::isAbsolutePath(clean) || clean.startsWith(u"..")) { err(l, QStringLiteral("/installer must be a file in the payload")); return; }
                if (!opts.payloadDir.isEmpty() && !QFileInfo(QDir(opts.payloadDir).filePath(clean)).isFile()) {
                    err(l, QStringLiteral("/installer %1 is not in the payload").arg(r.installer));
                    return;
                }
                r.installer = clean;
            }
            r.args = {pos[0].toLower()};
            if (pos.size() == 2) r.args << pos[1];
        } else if (r.kind == u"command") {
            const auto m = pos.size() == 1 ? cmdRe.match(pos[0]) : QRegularExpressionMatch();
            if (!m.hasMatch()) { err(l, QStringLiteral("Requires command takes one \"name\" or \"name>=version\"")); return; }
            r.args = {m.captured(1)};
            if (!m.captured(3).isEmpty()) r.args << m.captured(3);
        } else if (r.kind == u"check") {
            if (pos.size() != 1) { err(l, QStringLiteral("expected: Requires check Function")); return; }
            r.args = pos;
            validators << ValidatorUse{pos[0], QStringLiteral("@requires"), l.file, l.line, t[2].col + l.colOffset};
        } else {
            err(l, t[1], QStringLiteral("Requires: unknown kind '%1' (os, diskspace, runtime, command, check)").arg(t[1].text));
            return;
        }
        prog.requirements.push_back(r.toStd());
    }

    // Activation "url" /page id /key VAR [/out "A|B"] [/pubkey "base64"] [/timeout s] [/offline allow|deny]
    QtActivation activation;
    int activationFile = 0, activationLine = 0;
    void activationDirective(const Line &l, const QList<Word> &t)
    {
        if (prog.activation.enabled()) { err(l, QStringLiteral("Activation is given twice")); return; }
        QtActivation a;
        QStringList pos;
        for (int i = 1; i < t.size(); ++i) {
            if (t[i].startsQuoted || !t[i].text.startsWith(u'/')) { pos << t[i].text; continue; }
            const QString fl = t[i].text.toLower();
            if (i + 1 >= t.size()) { err(l, t[i], QStringLiteral("%1 needs a value").arg(t[i].text)); return; }
            const Word &v = t[++i];
            if (hasVariables(v.text)) { err(l, v, QStringLiteral("Activation %1 must be literal").arg(fl)); return; }
            if (fl == u"/page") a.page = v.text;
            else if (fl == u"/key") a.keyVar = v.text.toUpper();
            else if (fl == u"/out") a.outVars = v.text.toUpper().split(u'|', Qt::SkipEmptyParts);
            else if (fl == u"/pubkey") {
                const auto raw = QByteArray::fromBase64Encoding(v.text.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
                if (!raw || raw.decoded.size() != 32) { err(l, v, QStringLiteral("/pubkey must be a base64 Ed25519 public key (32 bytes)")); return; }
                a.publicKey = v.text;
            } else if (fl == u"/timeout") {
                bool ok = false;
                a.timeoutSec = v.text.toInt(&ok);
                if (!ok || a.timeoutSec < 1 || a.timeoutSec > 120) { err(l, v, QStringLiteral("/timeout must be 1 to 120 seconds")); return; }
            } else if (fl == u"/offline") {
                if (v.text.compare(u"allow", Qt::CaseInsensitive) != 0 && v.text.compare(u"deny", Qt::CaseInsensitive) != 0) { err(l, v, QStringLiteral("/offline must be allow or deny")); return; }
                a.offlineAllowed = v.text.compare(u"allow", Qt::CaseInsensitive) == 0;
            } else if (fl == u"/deactivate") {
                a.deactivateUrl = v.text;   // "auto" is resolved below, once the URL is known
            } else { err(l, t[i - 1], QStringLiteral("unknown Activation flag '%1'").arg(t[i - 1].text)); return; }
        }
        if (pos.size() != 1) { err(l, QStringLiteral("expected: Activation \"https://...\" /page ID /key VAR [/out \"A|B\"] [/pubkey KEY] [/timeout S] [/offline allow|deny] [/deactivate auto|URL]")); return; }
        if (a.deactivateUrl.compare(u"auto", Qt::CaseInsensitive) == 0) {
            // ".../v1/activate" -> ".../v1/deactivate"
            QUrl u(pos.first());
            const QString path = u.path();
            if (!path.endsWith(u"/activate")) { err(l, QStringLiteral("/deactivate auto needs an activation URL ending in /activate; give the URL instead")); return; }
            u.setPath(path.left(path.size() - 8) + QStringLiteral("deactivate"));
            a.deactivateUrl = u.toString();
        }
        if (!a.deactivateUrl.isEmpty()) {
            const QUrl du(a.deactivateUrl);
            const bool local = du.host() == u"localhost" || du.host() == u"127.0.0.1";
            if (!du.isValid() || du.host().isEmpty() || !(du.scheme() == u"https" || (du.scheme() == u"http" && local))) {
                err(l, QStringLiteral("/deactivate must be an https URL (http only for localhost)"));
                return;
            }
        }
        if (hasVariables(pos[0])) { err(l, t[1], QStringLiteral("the activation URL must be literal")); return; }
        const QUrl url(pos[0], QUrl::StrictMode);
        const bool local = url.host() == u"localhost" || url.host() == u"127.0.0.1";
        if (!url.isValid() || url.host().isEmpty() || !(url.scheme() == u"https" || (url.scheme() == u"http" && local)))
            { err(l, t[1], QStringLiteral("the activation URL must be https:// (http only for localhost)")); return; }
        if (a.page.isEmpty() || a.keyVar.isEmpty()) { err(l, QStringLiteral("Activation needs /page and /key")); return; }
        for (const QString &v : a.outVars)
            if (!vars.contains(v)) { err(l, QStringLiteral("Activation /out variable '%1' must be declared with Var").arg(v)); return; }
        a.url = url.toString();
        prog.activation = a.toStd();
        activation = a;
        activationFile = l.file;
        activationLine = l.line;
    }
    void checkActivation()
    {
        const QtActivation &a = activation;
        if (!a.enabled()) return;
        auto fail = [&](const QString &m) { diags << make(activationFile, activationLine, 1, Diagnostic::Severity::Error, m); };
        for (const QtPage &p : pages) {
            if (p.type != u"custom" || p.id.compare(a.page, Qt::CaseInsensitive) != 0) continue;
            for (const QtField &f : p.fields)
                if (f.var == a.keyVar) {
                    if (f.kind != u"text") fail(QStringLiteral("Activation /key %1 must be a text field").arg(a.keyVar));
                    else if (!f.showIf.isEmpty()) fail(QStringLiteral("Activation /key %1 cannot depend on /if").arg(a.keyVar));
                    else if (a.outVars.contains(a.keyVar)) fail(QStringLiteral("Activation /out cannot overwrite the key"));
                    return;
                }
            fail(QStringLiteral("Activation: page '%1' has no field %2").arg(a.page, a.keyVar));
            return;
        }
        fail(QStringLiteral("Activation: no custom page '%1'").arg(a.page));
    }

    // A validate function runs before anything is journaled, so it may only read and compare: no op that changes the
    // system (nothing could undo it), no MessageBox (the wizard calls it on the GUI thread), no Quit.
    void checkValidator(const ValidatorUse &v)
    {
        auto fail = [&](QString msg) {
            if (v.page == u"@requires") msg.replace(QStringLiteral("page '@requires': validate function"), QStringLiteral("Requires check")).replace(QStringLiteral("page '@requires'"), QStringLiteral("Requires check")).replace(QStringLiteral("validate functions may"), QStringLiteral("check functions may"));
            diags << make(v.file, v.line, v.col, Diagnostic::Severity::Error, msg);
        };
        const int root = prog.functionIndex((v.func).toStdString());
        if (root < 0) { fail(QStringLiteral("page '%1': undefined validate function '%2'").arg(v.page, v.func)); return; }
        if (prog.functions[root].name.starts_with('.')) { fail(QStringLiteral("page '%1': a callback (%2) cannot be a validate function").arg(v.page, v.func)); return; }
        QList<int> todo{root};
        QSet<int> seen{root};
        while (!todo.isEmpty()) {
            for (const QtInstr &in : functionCode[todo.takeLast()]) {
                if (in.op == u"Call") {
                    if (in.target >= 0 && !seen.contains(in.target)) { seen.insert(in.target); todo << in.target; }
                    continue;
                }
                if (in.op.startsWith(QStringLiteral("__")) || in.op == u"Return" || in.op == u"Abort") continue;
                const OpSpec *spec = OpTable::find(in.op.toStdString());
                if (in.op == u"Quit" || in.op == u"MessageBox" || in.op == u"RebootRequired" || !spec || spec->mutating) {
                    fail(QStringLiteral("page '%1': validate function '%2' uses %3 (%4:%5); validate functions may only read and compare")
                             .arg(v.page, v.func, in.op, in.file >= 0 && in.file < sources.size() ? QFileInfo(sources[in.file]).fileName() : QString()).arg(in.line));
                    return;
                }
            }
        }
    }

    // ---------- command dispatch ----------
    void handle(const Line &l)
    {
        QString terr;
        const QList<Word> toks = tokenize(l.text, &terr);
        if (!terr.isEmpty()) { err(l, terr); return; }
        if (toks.isEmpty()) return;
        const QString raw = toks[0].text;

        if (raw.startsWith(u"${")) { handleLogic(l, toks); return; }
        handleCommand(l, toks);
    }

    void handleCommand(const Line &l, const QList<Word> &toks)
    {
        QString cmd = toks[0].text;
        // label definition
        static const QRegularExpression labelRe(QStringLiteral("^([A-Za-z_][A-Za-z0-9_]*):$"));
        if (toks.size() == 1) {
            if (const auto m = labelRe.match(cmd); m.hasMatch()) {
                if (blockKind == BlockKind::None) { err(l, toks[0], QStringLiteral("label outside Section/Function")); return; }
                if (!live()) return;
                const QString n = m.captured(1).toLower();
                if (labels.contains(n)) { err(l, toks[0], QStringLiteral("label '%1' defined twice").arg(m.captured(1))); return; }
                labels.insert(n, ip());
                return;
            }
        }
        // platform suffix
        QString suffixOs;
        for (const char *os : {"windows", "macos", "linux"}) {
            const QString suf = QStringLiteral(".") + QLatin1String(os);
            if (cmd.endsWith(suf, Qt::CaseInsensitive) && cmd.size() > suf.size()) {
                suffixOs = QLatin1String(os);
                cmd.chop(suf.size());
            }
        }
        const QString lc = cmd.toLower();
        const bool suffixLive = suffixOs.isEmpty() || suffixOs == opts.target.os;

        // header and structure
        if (lc == u"section") return beginSection(l, toks);
        if (lc == u"sectionend") return endSection(l, toks);
        if (lc == u"function") return beginFunction(l, toks);
        if (lc == u"functionend") return endFunction(l, toks);
        if (blockKind == BlockKind::None) return header(l, toks, lc, suffixOs);
        if (!suffixLive) { validateOnly(l, toks, lc); return; }

        if (lc == u"goto") {
            if (toks.size() != 2) { err(l, QStringLiteral("Goto expects one label")); return; }
            QtInstr i; i.op = "__jmp";
            const int idx = put(i, l);
            if (idx >= 0) fixups << Fixup{idx, -1, toks[1].text, l.line, l.file, toks[1].col + l.colOffset};
            return;
        }
        if (lc == u"call") {
            if (toks.size() != 2) { err(l, QStringLiteral("Call expects one function name")); return; }
            const int f = prog.functionIndex((toks[1].text).toStdString());
            if (f < 0) { err(l, toks[1], QStringLiteral("undefined function '%1'").arg(toks[1].text)); return; }
            QtInstr i; i.op = "Call"; i.target = f;
            put(i, l);
            return;
        }
        if (lc == u"return" || lc == u"quit") {
            if (toks.size() != 1) { err(l, QStringLiteral("%1 takes no arguments").arg(cmd)); return; }
            QtInstr i; i.op = lc == u"return" ? "Return" : "Quit";
            put(i, l);
            return;
        }
        if (lc == u"abort") {
            if (toks.size() > 2) { err(l, QStringLiteral("Abort takes at most one message")); return; }
            QtInstr i; i.op = "Abort";
            if (toks.size() == 2 && checkString(l, toks[1], toks[1].text)) i.args << toks[1].text;
            put(i, l);
            return;
        }
        if (lc == u"file") { compileFileOp(l, toks); return; }
        if (OpTable::isControl(lc.toStdString())) { err(l, toks[0], QStringLiteral("'%1' is only allowed outside Section/Function").arg(cmd)); return; }
        compileOp(l, toks, lc, true);
    }

    void validateOnly(const Line &l, const QList<Word> &toks, const QString &lc)
    {
        if (lc == u"goto" || lc == u"call" || lc == u"return" || lc == u"quit" || lc == u"abort") return;
        if (lc == u"file") { compileFileOp(l, toks, true); return; }
        compileOp(l, toks, lc, false);
    }

    // ---------- header ----------
    void header(const Line &l, QList<Word> t, const QString &lc, const QString &suffixOs)
    {
        auto need = [&](int n) {
            if (t.size() != n + 1) { err(l, QStringLiteral("%1 expects %2 argument(s)").arg(t[0].text).arg(n)); return false; }
            return true;
        };
        if (lc == u"product") {
            if (!need(1)) return;
            static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]*$"));
            if (!re.match(t[1].text).hasMatch()) { err(l, t[1], QStringLiteral("invalid product id '%1'").arg(t[1].text)); return; }
            prog.product = t[1].text.toStdString();
        } else if (lc == u"name") {
            if (!need(1)) return;
            prog.name = t[1].text.toStdString();
        } else if (lc == u"version") {
            if (!need(1)) return;
            if (!Version::parse(t[1].text)) { err(l, t[1], QStringLiteral("'%1' is not a valid semantic version").arg(t[1].text)); return; }
            prog.version = t[1].text.toStdString();
        } else if (lc == u"installdir") {
            if (!need(1)) return;
            if (!checkString(l, t[1], t[1].text)) return;
            if (suffixOs.isEmpty()) dirGeneric = t[1].text;
            else if (suffixOs == opts.target.os) dirSpecific = t[1].text;
        } else if (lc == u"requestexecutionlevel") {
            if (!need(1)) return;
            const QString v = t[1].text.toLower();
            if (v != u"admin" && v != u"user") { err(l, t[1], QStringLiteral("RequestExecutionLevel must be 'admin' or 'user'")); return; }
            prog.execLevel = v.toStdString();
        } else if (lc == u"wizardicon" || lc == u"wizardimage") {
            // WizardIcon|WizardImage "path/in/payload.png": the publisher's art for the setup wizard
            if (!need(1)) return;
            if (hasVariables(t[1].text)) { err(l, t[1], QStringLiteral("%1 must be a literal path").arg(t[0].text)); return; }
            bool ok;
            const QString rel = cleanRel(unescapeLiteral(t[1].text).value_or(t[1].text), &ok);
            if (!ok) { err(l, t[1], QStringLiteral("%1 '%2' must be relative to the payload and stay inside it").arg(t[0].text, t[1].text)); return; }
            static const QStringList kImages = {"png", "jpg", "jpeg", "bmp"};
            if (!kImages.contains(QFileInfo(rel).suffix().toLower())) { err(l, t[1], QStringLiteral("%1 must be a .png, .jpg or .bmp image").arg(t[0].text)); return; }
            if (!opts.payloadDir.isEmpty()) {   // with a payload at hand, the file must be in it
                const QString root = QDir(opts.payloadDir).canonicalPath();
                const QString canon = QFileInfo(QDir(opts.payloadDir).filePath(rel)).canonicalFilePath();
                if (root.isEmpty() || !canon.startsWith(root + u'/') || !QFileInfo(canon).isFile()) {
                    err(l, t[1], QStringLiteral("%1 '%2' is not a file in the payload").arg(t[0].text, rel));
                    return;
                }
            }
            if (!suffixOs.isEmpty() && suffixOs != opts.target.os) return;
            (lc == u"wizardicon" ? prog.wizardIcon : prog.wizardImage) = rel.toStdString();
        } else if (lc == u"macbundleid") {
            // MacBundleId "com.acme.studio": what `updraftctl macapp` names the setup app (reverse DNS)
            if (!need(1)) return;
            static const QRegularExpression id(QStringLiteral("^[A-Za-z0-9-]+(\\.[A-Za-z0-9-]+)+$"));
            if (!id.match(t[1].text).hasMatch()) { err(l, t[1], QStringLiteral("MacBundleId must be reverse DNS like \"com.acme.studio\"")); return; }
            prog.macBundleId = t[1].text.toStdString();
        } else if (lc == u"wizardcolor") {
            // WizardColor "#RRGGBB": the accent for buttons, progress and the default art
            if (!need(1)) return;
            static const QRegularExpression hex(QStringLiteral("^#[0-9A-Fa-f]{6}$"));
            if (!hex.match(t[1].text).hasMatch()) { err(l, t[1], QStringLiteral("WizardColor must be a colour like \"#0F766E\"")); return; }
            if (!suffixOs.isEmpty() && suffixOs != opts.target.os) return;
            prog.wizardColor = t[1].text.toUpper().toStdString();
        } else if (lc == u"activation") {
            activationDirective(l, t);
        } else if (lc == u"requires") {
            requiresDirective(l, t);
        } else if (lc == u"var") {
            // declared during prescan
        } else if (lc == u"langstring") {
            // LangString NAME lang "text" [lang "text"]...   (the name was declared as a variable by the prescan)
            if (t.size() < 4 || t.size() % 2 != 0) { err(l, QStringLiteral("expected: LangString NAME lang \"text\" [lang \"text\"]...")); return; }
            const QString name = t[1].text.toUpper();
            if (langStrings.contains(name)) { err(l, t[1], QStringLiteral("LangString '%1' is defined twice").arg(t[1].text)); return; }
            static const QRegularExpression langRe(QStringLiteral("^[a-z]{2,3}(-[A-Za-z0-9]{2,8})?$"));
            QMap<QString, QString> per;
            for (int i = 2; i + 1 < t.size(); i += 2) {
                const QString lang = t[i].text.toLower();
                if (!langRe.match(lang).hasMatch()) { err(l, t[i], QStringLiteral("'%1' is not a language code (use e.g. en, de, pt-BR)").arg(t[i].text)); return; }
                if (per.contains(lang)) { err(l, t[i], QStringLiteral("language '%1' given twice for %2").arg(lang, t[1].text)); return; }
                if (hasVariables(t[i + 1].text)) { err(l, t[i + 1], QStringLiteral("LangString texts cannot reference variables")); return; }
                const auto text = unescapeLiteral(t[i + 1].text);
                if (!text) { err(l, t[i + 1], QStringLiteral("invalid escape in LangString text")); return; }
                per.insert(lang, *text);
            }
            langStrings.insert(name, per);
        } else if (lc == u"pageend") {
            if (!inCustomPage) { err(l, QStringLiteral("PageEnd without Page custom")); return; }
            if (!pageSkipped) {
                if (curPage.fields.isEmpty()) err(l, QStringLiteral("Page custom '%1' has no Field").arg(curPage.id));
                else addPage(curPage);
            }
            inCustomPage = false;
        } else if (lc == u"field") {
            if (!inCustomPage) { err(l, QStringLiteral("Field is only allowed between 'Page custom' and 'PageEnd'")); return; }
            customField(l, t);
        } else if (lc == u"page") {
            if (inCustomPage) { err(l, QStringLiteral("Page inside a custom page (missing PageEnd?)")); return; }
            if (t.size() < 2) { err(l, QStringLiteral("Page needs a type")); return; }
            const QString type = t[1].text.toLower();
            if (!kPages.contains(type)) { err(l, t[1], QStringLiteral("unknown page type '%1'").arg(t[1].text)); return; }
            if (type == u"custom") {
                // trailing `/validate Func`
                QString validate;
                Word validateTok;
                if (t.size() >= 2 && !t[t.size() - 2].startsQuoted && t[t.size() - 2].text.compare(QStringLiteral("/validate"), Qt::CaseInsensitive) == 0) {
                    validateTok = t.last();
                    validate = validateTok.text;
                    t.removeLast();
                    t.removeLast();
                }
                for (int i = 2; i < t.size(); ++i)
                    if (!t[i].startsQuoted && t[i].text.startsWith(u'/')) { err(l, t[i], QStringLiteral("unknown or incomplete Page flag '%1' (expected /validate Function)").arg(t[i].text)); return; }
                if (t.size() < 3 || t.size() > 4) { err(l, QStringLiteral("expected: Page custom \"id\" [\"Title\"] [/validate Function]")); return; }
                static const QRegularExpression idRe(QStringLiteral("^[A-Za-z][A-Za-z0-9_.-]*$"));
                if (!idRe.match(t[2].text).hasMatch()) { err(l, t[2], QStringLiteral("invalid page id '%1'").arg(t[2].text)); return; }
                if (!checkString(l, t[2], t[2].text)) return;
                if (t.size() == 4 && !checkString(l, t[3], t[3].text)) return;
                inCustomPage = true;
                pageSkipped = !suffixOs.isEmpty() && suffixOs != opts.target.os;
                curPage = QtPage();
                curPage.type = type;
                curPage.id = t[2].text;
                curPage.title = t.size() == 4 ? t[3].text : t[2].text;
                curPage.validate = validate;
                if (!validate.isEmpty() && !pageSkipped) validators << ValidatorUse{validate, curPage.id, l.file, l.line, validateTok.col + l.colOffset};
                if (!pageSkipped) {
                    if (pageIds.contains(curPage.id.toLower())) err(l, t[2], QStringLiteral("duplicate page id '%1'").arg(curPage.id));
                    pageIds.insert(curPage.id.toLower());
                }
                return;
            }
            if (!suffixOs.isEmpty() && suffixOs != opts.target.os) return;
            QtPage p; p.type = type;
            for (int i = 2; i < t.size(); ++i) {
                if (!checkString(l, t[i], t[i].text)) return;
                p.args << t[i].text;
            }
            addPage(p);
        } else if (OpTable::find(lc.toStdString()) || lc == u"goto" || lc == u"call" || lc == u"return" || lc == u"abort" || lc == u"quit" || lc == u"file") {
            err(l, t[0], QStringLiteral("command '%1' must be inside a Section or Function").arg(t[0].text));
        } else {
            err(l, t[0], QStringLiteral("unknown command '%1'").arg(t[0].text));
        }
    }

    void addPage(const QtPage &p)
    {
        pages << p;
        prog.pages.push_back(p.toStd());
    }

    // Field <kind> VAR "label" ["default"] [/required] [/pattern "re"] [/options "a|b|c"]
    void customField(const Line &l, const QList<Word> &t)
    {
        if (pageSkipped) return;
        QtField f;
        QStringList pos;
        QList<Word> posTok;
        for (int i = 1; i < t.size(); ++i) {
            if (!t[i].startsQuoted && t[i].text.startsWith(u'/')) {
                const QString fl = t[i].text.toLower();
                if (fl == u"/required") f.required = true;
                else if (fl == u"/if" && i + 1 < t.size()) {
                    // shown only while a checkbox above it on this page is ticked
                    const Word &v = t[++i];
                    const QString ctl = v.text.toUpper();
                    const auto it = std::find_if(curPage.fields.cbegin(), curPage.fields.cend(), [&](const QtField &o) { return o.var == ctl; });
                    if (it == curPage.fields.cend() || it->kind != u"check") { err(l, v, QStringLiteral("/if needs a check field earlier on this page, not '%1'").arg(v.text)); return; }
                    f.showIf = ctl;
                }
                else if ((fl == u"/pattern" || fl == u"/options") && i + 1 < t.size()) {
                    const Word &v = t[++i];
                    if (!checkString(l, v, v.text)) return;
                    if (fl == u"/pattern") {
                        if (!base::Regex::compile(v.text.toStdString())) { err(l, v, QStringLiteral("invalid regular expression '%1'").arg(v.text)); return; }
                        f.pattern = v.text;
                    } else {
                        f.options = v.text.split(u'|', Qt::SkipEmptyParts);
                    }
                } else {
                    err(l, t[i], QStringLiteral("unknown or incomplete Field flag '%1'").arg(t[i].text));
                    return;
                }
            } else {
                pos << t[i].text;
                posTok << t[i];
            }
        }
        if (pos.size() < 3 || pos.size() > 4) { err(l, QStringLiteral("expected: Field <text|check|dir|combo|radio> VAR \"label\" [\"default\"] [flags]")); return; }
        f.kind = pos[0].toLower();
        if (!QStringList{"text", "check", "dir", "combo", "radio"}.contains(f.kind)) { err(l, posTok[0], QStringLiteral("unknown field kind '%1'").arg(pos[0])); return; }
        f.var = pos[1].toUpper();
        if (!vars.contains(f.var)) { err(l, posTok[1], QStringLiteral("field variable '%1' must be declared with Var").arg(pos[1])); return; }
        for (const QtField &o : curPage.fields)
            if (o.var == f.var) { err(l, posTok[1], QStringLiteral("variable '%1' is bound by two fields of this page").arg(pos[1])); return; }
        f.label = pos[2];
        if (pos.size() == 4) f.def = pos[3];
        if (!checkString(l, posTok[2], f.label)) return;
        if (pos.size() == 4 && !checkString(l, posTok[3], f.def)) return;
        const bool choice = f.kind == u"combo" || f.kind == u"radio";
        if (choice && f.options.size() < 2) { err(l, QStringLiteral("%1 fields need /options \"a|b|...\" with at least two choices").arg(f.kind)); return; }
        if (!choice && !f.options.isEmpty()) { err(l, QStringLiteral("/options only applies to combo and radio fields")); return; }
        if (f.kind == u"check" && !f.pattern.isEmpty()) { err(l, QStringLiteral("/pattern does not apply to check fields")); return; }
        if (choice && f.def.isEmpty()) f.def = f.options.first();
        if (choice && !f.options.contains(f.def)) { err(l, posTok.last(), QStringLiteral("default '%1' is not one of the options").arg(f.def)); return; }
        curPage.fields << f;
    }

    // ---------- sections and functions ----------
    void beginSection(const Line &l, const QList<Word> &t)
    {
        if (blockKind != BlockKind::None) { err(l, QStringLiteral("Section inside another Section/Function")); return; }
        curSection = QtSection();
        QStringList positional;
        for (int i = 1; i < t.size(); ++i) {
            if (!t[i].startsQuoted && t[i].text.startsWith(u'/')) {
                const QString f = t[i].text.toLower();
                if (f == u"/o") curSection.optional = true;
                else if (f == u"/required") curSection.required = true;
                else err(l, t[i], QStringLiteral("unknown Section flag '%1'").arg(t[i].text));
            } else {
                positional << t[i].text;
            }
        }
        if (positional.isEmpty() || positional.size() > 2) { err(l, QStringLiteral("Section expects: Section \"Name\" [ID] [/o] [/required]")); }
        if (curSection.optional && curSection.required) err(l, QStringLiteral("a Section cannot be both /o and /required"));
        if (!positional.isEmpty()) curSection.name = positional[0];
        if (positional.size() == 2) {
            curSection.id = positional[1];
            if (sectionIds.contains(curSection.id.toUpper()))
                err(l, QStringLiteral("duplicate section id '%1'").arg(curSection.id));
            sectionIds.insert(curSection.id.toUpper());
        }
        blockKind = BlockKind::Section;
        blockLine = l.line;
        blockFile = l.file;
        cur.clear();
    }
    void endSection(const Line &l, const QList<Word> &)
    {
        if (blockKind != BlockKind::Section) { err(l, QStringLiteral("SectionEnd without Section")); return; }
        closeBlock(&l);
    }
    void beginFunction(const Line &l, const QList<Word> &t)
    {
        if (blockKind != BlockKind::None) { err(l, QStringLiteral("Function inside another Section/Function")); return; }
        if (t.size() != 2) { err(l, QStringLiteral("Function expects a name")); return; }
        const QString n = t[1].text;
        static const QRegularExpression re(QStringLiteral("^[A-Za-z_.][A-Za-z0-9_.]*$"));
        if (!re.match(n).hasMatch()) err(l, t[1], QStringLiteral("invalid function name '%1'").arg(n));
        if ((n.startsWith(u'.') || n.startsWith(u"un.", Qt::CaseInsensitive)) && !kCallbacks.contains(n, Qt::CaseInsensitive)) {
            // un.<section id>: runs when Modify removes that section (checked in finish(), sections may come later)
            if (n.startsWith(u"un.", Qt::CaseInsensitive) && n.size() > 3) sectionUndoFns << SectionUndoUse{n, l.file, l.line, t[1].col + l.colOffset};
            else err(l, t[1], QStringLiteral("unknown callback '%1'").arg(n));
        }
        curFunction = prog.functionIndex((n).toStdString());
        blockKind = BlockKind::Function;
        blockLine = l.line;
        blockFile = l.file;
        cur.clear();
    }
    void endFunction(const Line &l, const QList<Word> &)
    {
        if (blockKind != BlockKind::Function) { err(l, QStringLiteral("FunctionEnd without Function")); return; }
        closeBlock(&l);
    }

    // ---------- ordinary ops ----------
    struct Parsed {
        QList<Word> pos;
        QMap<QString, QStringList> flags;
        bool nofail = false;
        bool ok = true;
    };

    Parsed splitArgs(const Line &l, const QList<Word> &t, const OpSpec &spec)
    {
        Parsed p;
        static const QRegularExpression flagRe(QStringLiteral("^/([A-Za-z][A-Za-z0-9_-]*)(?:=(.*))?$"),
                                               QRegularExpression::DotMatchesEverythingOption);
        for (int i = 1; i < t.size(); ++i) {
            const auto m = t[i].startsQuoted ? QRegularExpressionMatch() : flagRe.match(t[i].text);
            if (m.hasMatch()) {
                const QString name = m.captured(1).toLower();
                if (name == u"nofail") { p.nofail = true; continue; }
                if (const auto f = spec.flags.find(name.toStdString()); f != spec.flags.end()) {
                    const int arity = f->second;
                    if (m.hasCaptured(2)) {
                        p.flags[name] << m.captured(2);
                    } else if (arity == 1) {
                        if (i + 1 >= t.size()) { err(l, t[i], QStringLiteral("flag /%1 needs a value").arg(name)); p.ok = false; break; }
                        p.flags[name] << t[++i].text;
                    } else {
                        p.flags[name] << QStringLiteral("1");
                    }
                    continue;
                }
            }
            p.pos << t[i];
        }
        return p;
    }

    void compileOp(const Line &l, const QList<Word> &toks, const QString &lc, bool liveCmd)
    {
        const OpSpec *spec = OpTable::find(lc.toStdString());
        if (!spec) { err(l, toks[0], QStringLiteral("unknown command '%1'").arg(toks[0].text)); return; }
        if (liveCmd && live() && !spec->runsOn(opts.target.os.toStdString())) {
            err(l, toks[0], QStringLiteral("'%1' is not supported on %2").arg(QString::fromStdString(spec->name), opts.target.os));
            return;
        }
        Parsed p = splitArgs(l, toks, *spec);
        if (!p.ok) return;
        const int n = int(p.pos.size());
        if (n < spec->minArgs || (spec->maxArgs >= 0 && n > spec->maxArgs)) {
            err(l, toks[0], QStringLiteral("%1 expects %2 argument(s), got %3")
                                .arg(QString::fromStdString(spec->name),
                                     spec->maxArgs < 0 ? QStringLiteral("at least %1").arg(spec->minArgs)
                                     : spec->minArgs == spec->maxArgs ? QString::number(spec->minArgs)
                                                                      : QStringLiteral("%1-%2").arg(spec->minArgs).arg(spec->maxArgs))
                                .arg(n));
            return;
        }
        if (spec->requiresSD && !p.flags.contains(QStringLiteral("sd"))) {
            err(l, toks[0], QStringLiteral("%1 requires /SD <default> (unattended installs cannot answer it)").arg(QString::fromStdString(spec->name)));
            return;
        }
        QtInstr in;
        in.op = QString::fromStdString(spec->name);
        in.nofail = p.nofail;
        in.flags = p.flags;
        bool ok = true;
        for (int i = 0; i < n; ++i) {
            const Word &t = p.pos[i];
            if (spec->isOutVar(i)) {
                if (!t.text.startsWith(u'$')) { err(l, t, QStringLiteral("argument %1 must be a variable (e.g. $0)").arg(i + 1)); ok = false; continue; }
                const QString u = t.text.mid(1).toUpper();
                if (!varKnown(u)) { err(l, t, QStringLiteral("undefined variable $%1").arg(u)); ok = false; continue; }
                if (readOnly().contains(u)) { err(l, t, QStringLiteral("$%1 is read-only").arg(u)); ok = false; continue; }
                in.args << u;
            } else if (spec->isLabel(i)) {
                in.args << t.text; // patched below
            } else {
                ok = checkString(l, t, t.text) && ok;
                in.args << t.text;
            }
        }
        for (auto it = p.flags.begin(); it != p.flags.end(); ++it)
            for (const QString &v : it.value())
                if (v != u"1") ok = checkString(l, toks[0], v) && ok;
        if (spec->name == "MessageBox") ok = validateMessageBox(l, toks[0], in) && ok;
        if (!ok || !liveCmd || !live()) return;
        const int idx = put(in, l);
        if (idx < 0) return;
        for (int pos : spec->labels)
            if (pos < in.args.size()) {
                if (in.args[pos].isEmpty()) continue;
                fixups << Fixup{idx, pos, in.args[pos], l.line, l.file, toks[0].col + l.colOffset};
            }
    }

    bool validateMessageBox(const Line &l, const Word &t, const QtInstr &in)
    {
        static const QRegularExpression typeRe(QStringLiteral("^MB_(OK|OKCANCEL|YESNO|YESNOCANCEL|RETRYCANCEL|ABORTRETRYIGNORE)(\\|MB_ICON(INFORMATION|QUESTION|EXCLAMATION|STOP))?$"));
        static const QSet<QString> ids = {"IDOK", "IDCANCEL", "IDYES", "IDNO", "IDRETRY", "IDABORT", "IDIGNORE"};
        bool ok = true;
        if (!typeRe.match(in.args[0].toUpper()).hasMatch()) { err(l, t, QStringLiteral("invalid MessageBox type '%1'").arg(in.args[0])); ok = false; }
        const QString sd = in.flags.value(QStringLiteral("sd")).value(0).toUpper();
        if (!ids.contains(sd)) { err(l, t, QStringLiteral("invalid /SD value '%1'").arg(sd)); ok = false; }
        for (int i = 2; i < in.args.size(); i += 2) {
            if (!ids.contains(in.args[i].toUpper())) { err(l, t, QStringLiteral("expected IDxxx, got '%1'").arg(in.args[i])); ok = false; }
            if (i + 1 >= in.args.size()) { err(l, t, QStringLiteral("%1 needs a label").arg(in.args[i])); ok = false; }
        }
        return ok;
    }

    // ---------- File ----------
    static QString cleanRel(const QString &s, bool *ok)
    {
        QString p = normalizePath(s);
        *ok = !(p.isEmpty() || p.startsWith(u'/') || (p.size() > 1 && p[1] == u':'));
        const QStringList parts = p.split(u'/');
        for (const QString &x : parts)
            if (x == u"..") *ok = false;
        return QDir::cleanPath(p);
    }

    void compileFileOp(const Line &l, const QList<Word> &toks, bool dead = false)
    {
        const OpSpec *spec = OpTable::find("File");
        Parsed p = splitArgs(l, toks, *spec);
        if (!p.ok) return;
        if (p.pos.isEmpty()) { err(l, toks[0], QStringLiteral("File needs at least one source")); return; }
        const bool recursive = p.flags.contains(QStringLiteral("r"));
        QStringList sources, excludes;
        for (const Word &t : std::as_const(p.pos)) {
            if (hasVariables(t.text)) { err(l, t, QStringLiteral("File sources must be literal paths (resolved at compile time)")); return; }
            bool ok;
            const QString rel = cleanRel(unescapeLiteral(t.text).value_or(t.text), &ok);
            if (!ok) { err(l, t, QStringLiteral("File source '%1' must be relative to the payload and stay inside it").arg(t.text)); return; }
            sources << rel;
        }
        for (const QString &x : p.flags.value(QStringLiteral("x"))) excludes << normalizePath(x);
        QString oname;
        if (p.flags.contains(QStringLiteral("oname"))) {
            bool ok;
            oname = cleanRel(p.flags.value(QStringLiteral("oname")).value(0), &ok);
            if (!ok) { err(l, toks[0], QStringLiteral("/oname must be a relative path")); return; }
        }
        if (dead || !live()) return;
        QtInstr in;
        in.op = "File";
        in.nofail = p.nofail;
        in.args = sources;
        if (!opts.payloadDir.isEmpty()) {
            QJsonArray entries;
            QString e;
            if (!resolveFiles(sources, recursive, excludes, oname, &entries, &e)) { err(l, toks[0], e); return; }
            in.data = entries;
        } else {
            in.data = QJsonArray();
        }
        put(in, l);
    }

    static bool globMatch(const QString &pattern, const QString &name)
    {
        return QRegularExpression(QRegularExpression::wildcardToRegularExpression(pattern)).match(name).hasMatch();
    }

    bool resolveFiles(const QStringList &sources, bool recursive, const QStringList &excludes, const QString &oname,
                      QJsonArray *out, QString *error)
    {
        const QString root = QDir(opts.payloadDir).canonicalPath();
        if (root.isEmpty()) { *error = QStringLiteral("payload directory '%1' does not exist").arg(opts.payloadDir); return false; }
        QMap<QString, QJsonObject> byDest;
        auto excluded = [&](const QString &rel) {
            for (const QString &x : excludes)
                if (globMatch(x, rel) || globMatch(x, QFileInfo(rel).fileName())) return true;
            return false;
        };
        auto addFile = [&](const QString &abs, const QString &dest, QString *e) {
            const QFileInfo fi(abs);
            if (fi.isSymLink()) { *e = QStringLiteral("payload contains a symlink: %1").arg(abs); return false; }
            const QString canon = fi.canonicalFilePath();
            if (!canon.startsWith(root + u'/')) { *e = QStringLiteral("'%1' resolves outside the payload").arg(abs); return false; }
            if (byDest.contains(dest)) { *e = QStringLiteral("two sources map to the same destination '%1'").arg(dest); return false; }
            QFile f(canon);
            if (!f.open(QIODevice::ReadOnly)) { *e = QStringLiteral("cannot read '%1'").arg(abs); return false; }
            QCryptographicHash h(QCryptographicHash::Sha256);
            h.addData(&f);
            const bool exec = fi.permissions().testFlag(QFileDevice::ExeOwner);
            byDest.insert(dest, QJsonObject{{"src", canon.mid(root.size() + 1)}, {"dest", dest}, {"size", fi.size()},
                                            {"sha256", QString::fromLatin1(h.result().toHex())}, {"mode", exec ? 0755 : 0644}});
            return true;
        };
        for (const QString &pat : sources) {
            const QString parentRel = pat.contains(u'/') ? pat.left(pat.lastIndexOf(u'/')) : QString();
            const QString namePat = pat.mid(pat.lastIndexOf(u'/') + 1);
            const QString parentAbs = parentRel.isEmpty() ? root : root + u'/' + parentRel;
            const QDir pd(parentAbs);
            if (!pd.exists()) { *error = QStringLiteral("File: no files match '%1'").arg(pat); return false; }
            int matches = 0;
            const QFileInfoList entries = pd.entryInfoList({namePat}, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden,
                                                           QDir::Name);
            for (const QFileInfo &fi : entries) {
                const QString relFromRoot = (parentRel.isEmpty() ? QString() : parentRel + u'/') + fi.fileName();
                if (excluded(relFromRoot)) continue;
                if (fi.isDir()) {
                    if (!recursive) continue;
                    ++matches;
                    byDest.insert(fi.fileName(), QJsonObject{{"dir", fi.fileName()}});
                    QDirIterator it(fi.absoluteFilePath(), QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                                    QDirIterator::Subdirectories);
                    QStringList found;
                    while (it.hasNext()) found << it.next();
                    found.sort();
                    for (const QString &abs : std::as_const(found)) {
                        const QString sub = QDir(fi.absoluteFilePath()).relativeFilePath(abs);
                        if (excluded(relFromRoot + u'/' + sub)) continue;
                        const QString dest = fi.fileName() + u'/' + sub;
                        if (QFileInfo(abs).isDir() && !QFileInfo(abs).isSymLink()) byDest.insert(dest, QJsonObject{{"dir", dest}});
                        else if (!addFile(abs, dest, error)) return false;
                    }
                } else {
                    ++matches;
                    if (!oname.isEmpty() && (matches > 1 || sources.size() > 1 || recursive)) {
                        *error = QStringLiteral("/oname needs exactly one matching file");
                        return false;
                    }
                    if (!addFile(fi.absoluteFilePath(), oname.isEmpty() ? fi.fileName() : oname, error)) return false;
                }
            }
            if (matches == 0) { *error = QStringLiteral("File: no files match '%1'").arg(pat); return false; }
            if (!oname.isEmpty() && (matches != 1 || sources.size() != 1 || recursive)) {
                *error = QStringLiteral("/oname needs exactly one matching file");
                return false;
            }
        }
        for (const QJsonObject &o : std::as_const(byDest)) out->append(o);
        return true;
    }

    // ---------- ${If} family ----------
    void handleLogic(const Line &l, const QList<Word> &toks)
    {
        const QString raw = toks[0].text;
        static const QRegularExpression re(QStringLiteral("^\\$\\{([A-Za-z]+)\\}$"));
        const auto m = re.match(raw);
        if (!m.hasMatch()) { err(l, toks[0], QStringLiteral("malformed ${...} keyword '%1'").arg(raw)); return; }
        const QString kw = m.captured(1);
        if (blockKind == BlockKind::None) { err(l, toks[0], QStringLiteral("${%1} outside Section/Function").arg(kw)); return; }
        const QString k = kw.toLower();
        if (k == u"if") { beginIf(l, toks); }
        else if (k == u"elseif") { elseIf(l, toks); }
        else if (k == u"else") { elseBranch(l); }
        else if (k == u"endif") { endBlock(l, Frame::If); }
        else if (k == u"while") { beginWhile(l, toks); }
        else if (k == u"endwhile") { endBlock(l, Frame::While); }
        else if (k == u"foreach") { beginForEach(l, toks); }
        else if (k == u"endforeach") { endBlock(l, Frame::ForEach); }
        else err(l, toks[0], QStringLiteral("undefined constant ${%1}").arg(kw));
    }

    std::optional<Cond> parseCond(const Line &l, const QList<Word> &toks, int from)
    {
        // split into || groups, each into && atoms
        QList<QList<QList<Word>>> groups;
        groups.append(QList<QList<Word>>{QList<Word>{}});
        for (int i = from; i < toks.size(); ++i) {
            if (!toks[i].startsQuoted && toks[i].text == u"||") { groups.append(QList<QList<Word>>{QList<Word>{}}); continue; }
            if (!toks[i].startsQuoted && toks[i].text == u"&&") { groups.last().append(QList<Word>{}); continue; }
            groups.last().last().append(toks[i]);
        }
        QList<Cond> orTerms;
        for (const auto &andGroup : groups) {
            QList<Cond> andTerms;
            for (const auto &atom : andGroup) {
                auto a = parseAtom(l, atom);
                if (!a) return std::nullopt;
                andTerms << *a;
            }
            orTerms << foldList("and", andTerms);
        }
        return foldList("or", orTerms);
    }

    static Cond foldList(const char *kind, const QList<Cond> &terms)
    {
        const bool isAnd = QLatin1String(kind) == QLatin1String("and");
        QJsonArray dyn;
        for (const Cond &c : terms) {
            if (c.constant) {
                if (*c.constant != isAnd) return {constJson(!isAnd), !isAnd};   // and: false wins; or: true wins
                continue;                                                     // neutral element
            }
            dyn.append(c.json);
        }
        if (dyn.isEmpty()) return {constJson(isAnd), isAnd};
        if (dyn.size() == 1) return {dyn[0].toObject(), std::nullopt};
        return {QJsonObject{{"k", kind}, {"c", dyn}}, std::nullopt};
    }

    std::optional<Cond> parseAtom(const Line &l, QList<Word> t)
    {
        if (t.isEmpty()) { err(l, QStringLiteral("empty condition")); return std::nullopt; }
        bool neg = false;
        if (!t[0].startsQuoted && t[0].text == u"!") { neg = true; t.removeFirst(); }
        else if (!t[0].startsQuoted && t[0].text.startsWith(u"!${")) { neg = true; t[0].text.remove(0, 1); }
        if (t.isEmpty()) { err(l, QStringLiteral("empty condition after '!'")); return std::nullopt; }
        Cond c;
        static const QRegularExpression predRe(QStringLiteral("^\\$\\{([A-Za-z]+)\\}$"));
        const auto pm = t[0].startsQuoted ? QRegularExpressionMatch() : predRe.match(t[0].text);
        if (pm.hasMatch()) {
            const QString n = pm.captured(1);
            if (n == u"IsWindows" || n == u"IsMacOS" || n == u"IsLinux") {
                if (t.size() != 1) { err(l, t[1], QStringLiteral("${%1} takes no argument").arg(n)); return std::nullopt; }
                const QString os = n == u"IsWindows" ? "windows" : n == u"IsMacOS" ? "macos" : "linux";
                const bool v = opts.target.os == os;
                c = {constJson(v), v};
            } else if (n == u"Silent") {
                if (t.size() != 1) { err(l, t[1], QStringLiteral("${Silent} takes no argument")); return std::nullopt; }
                c = {QJsonObject{{"k", "pred"}, {"n", "Silent"}}, std::nullopt};
            } else if (n == u"FileExists" || n == u"DirExists") {
                if (t.size() != 2) { err(l, t[0], QStringLiteral("${%1} takes one path").arg(n)); return std::nullopt; }
                if (!checkString(l, t[1], t[1].text)) return std::nullopt;
                c = {QJsonObject{{"k", "pred"}, {"n", n}, {"a", t[1].text}}, std::nullopt};
            } else {
                err(l, t[0], QStringLiteral("undefined constant ${%1}").arg(n));
                return std::nullopt;
            }
        } else {
            static const QSet<QString> ops = {"==", "!=", "<", "<=", ">", ">=", "V==", "V!=", "V<", "V<=", "V>", "V>="};
            if (t.size() != 3 || !ops.contains(t[1].text)) {
                err(l, t[0], QStringLiteral("expected a condition: value OP value, ${Predicate} [arg], or ! / && / || combinations"));
                return std::nullopt;
            }
            if (!checkString(l, t[0], t[0].text) || !checkString(l, t[2], t[2].text)) return std::nullopt;
            const QString op = t[1].text;
            c.json = QJsonObject{{"k", "cmp"}, {"op", op}, {"a", t[0].text}, {"b", t[2].text}};
            if (!hasVariables(t[0].text) && !hasVariables(t[2].text)) {
                const QString a = unescapeLiteral(t[0].text).value_or(t[0].text), b = unescapeLiteral(t[2].text).value_or(t[2].text);
                if (op.startsWith(u'V')) {
                    const auto r = compareVersions(op, a, b);
                    if (!r) { err(l, t[1], QStringLiteral("'%1' or '%2' is not a valid version").arg(a, b)); return std::nullopt; }
                    c = {constJson(*r), *r};
                } else {
                    const bool r = compareValues(op, a, b);
                    c = {constJson(r), r};
                }
            }
        }
        if (neg) {
            if (c.constant) c = {constJson(!*c.constant), !*c.constant};
            else c = {QJsonObject{{"k", "not"}, {"c", c.json}}, std::nullopt};
        }
        return c;
    }

    // sets frame.live and emits the conditional jump
    void decide(Frame &f, const std::optional<Cond> &cond, const Line &l)
    {
        if (!f.parentLive || !cond) { f.live = false; return; }
        if (cond->constant) {
            f.live = *cond->constant && !f.chainTaken;
            if (f.live) f.chainTaken = true;
            return;
        }
        if (f.chainTaken) { f.live = false; return; }
        f.live = true;
        QtInstr jf; jf.op = "__jf"; jf.data = cond->json;
        // emit manually: the frame may not be on the stack yet
        jf.line = l.line; jf.file = l.file;
        cur.append(jf);
        f.jf = ip() - 1;
    }

    void beginIf(const Line &l, const QList<Word> &toks)
    {
        if (frames.size() >= kMaxNesting) { err(l, QStringLiteral("blocks nested deeper than %1").arg(kMaxNesting)); return; }
        const auto c = parseCond(l, toks, 1);
        Frame f; f.kind = Frame::If; f.parentLive = live(); f.line = l.line;
        decide(f, c, l);
        frames.append(f);
    }
    void elseIf(const Line &l, const QList<Word> &toks)
    {
        if (frames.isEmpty() || frames.last().kind != Frame::If || frames.last().seenElse) { err(l, QStringLiteral("${ElseIf} without ${If}")); return; }
        const auto c = parseCond(l, toks, 1);
        Frame &f = frames.last();
        closeBranch(f);
        f.live = false;
        decide(f, c, l);
    }
    void elseBranch(const Line &l)
    {
        if (frames.isEmpty() || frames.last().kind != Frame::If || frames.last().seenElse) { err(l, QStringLiteral("${Else} without ${If}")); return; }
        Frame &f = frames.last();
        closeBranch(f);
        f.seenElse = true;
        f.live = f.parentLive && !f.chainTaken;
    }
    // at the end of an If branch: jump over the remaining branches and point the failed test here
    void closeBranch(Frame &f)
    {
        if (f.parentLive && f.live && !f.chainTaken) {
            QtInstr j; j.op = "__jmp"; j.line = 0;
            cur.append(j);
            f.endJumps << ip() - 1;
        }
        if (f.jf >= 0) { patch(f.jf, ip()); f.jf = -1; }
    }
    void endBlock(const Line &l, Frame::Kind kind)
    {
        if (frames.isEmpty() || frames.last().kind != kind) {
            err(l, QStringLiteral("unexpected block terminator (no matching opener)"));
            return;
        }
        Frame f = frames.takeLast();
        if (kind == Frame::If) {
            if (f.jf >= 0) patch(f.jf, ip());
            for (int j : f.endJumps) patch(j, ip());
        } else if (f.parentLive && f.live) {
            if (kind == Frame::ForEach) {
                QtInstr inc; inc.op = "IntOp"; inc.args = {f.var, QStringLiteral("$") + f.var, "+", "1"}; inc.line = l.line; inc.file = l.file;
                cur.append(inc);
            }
            QtInstr back; back.op = "__jmp"; back.target = f.loopTop; back.line = l.line; back.file = l.file;
            cur.append(back);
            if (f.jf >= 0) patch(f.jf, ip());
        }
    }
    void beginWhile(const Line &l, const QList<Word> &toks)
    {
        if (frames.size() >= kMaxNesting) { err(l, QStringLiteral("blocks nested deeper than %1").arg(kMaxNesting)); return; }
        const auto c = parseCond(l, toks, 1);
        Frame f; f.kind = Frame::While; f.parentLive = live(); f.line = l.line;
        f.loopTop = ip();
        decide(f, c, l);
        frames.append(f);
    }
    void beginForEach(const Line &l, const QList<Word> &toks)
    {
        if (frames.size() >= kMaxNesting) { err(l, QStringLiteral("blocks nested deeper than %1").arg(kMaxNesting)); return; }
        Frame f; f.kind = Frame::ForEach; f.parentLive = live(); f.line = l.line;
        bool ok = toks.size() == 4;
        if (!ok) err(l, QStringLiteral("${ForEach} expects: ${ForEach} $var from to"));
        else {
            if (!toks[1].text.startsWith(u'$') || !varKnown(toks[1].text.mid(1).toUpper()) || readOnly().contains(toks[1].text.mid(1).toUpper())) {
                err(l, toks[1], QStringLiteral("first argument must be a writable variable")); ok = false;
            }
            ok = checkString(l, toks[2], toks[2].text) && ok;
            ok = checkString(l, toks[3], toks[3].text) && ok;
        }
        if (!ok || !f.parentLive) { f.live = false; frames.append(f); return; }
        f.var = toks[1].text.mid(1).toUpper();
        QtInstr init; init.op = "StrCpy"; init.args = {f.var, toks[2].text}; init.line = l.line; init.file = l.file;
        cur.append(init);
        f.loopTop = ip();
        QtInstr jf; jf.op = "__jf"; jf.line = l.line; jf.file = l.file;
        jf.data = QJsonObject{{"k", "cmp"}, {"op", "<="}, {"a", QStringLiteral("$") + f.var}, {"b", toks[3].text}};
        cur.append(jf);
        f.jf = ip() - 1;
        f.live = true;
        frames.append(f);
    }
};

} // namespace

std::optional<Target> Target::parse(std::string_view id)
{
    const std::size_t dash = id.find('-');
    if (dash == std::string_view::npos || id.find('-', dash + 1) != std::string_view::npos) return std::nullopt;
    const std::string_view os = id.substr(0, dash), arch = id.substr(dash + 1);
    if (os != "windows" && os != "macos" && os != "linux") return std::nullopt;
    if (arch != "x64" && arch != "arm64" && arch != "x86") return std::nullopt;
    return Target{std::string(os), std::string(arch)};
}

bool isBuiltinVariable(const std::string &u)
{
    const QString q = QString::fromStdString(u);
    return builtins().contains(q) || isRegister(q);
}
bool isReadOnlyVariable(const std::string &u) { return readOnly().contains(QString::fromStdString(u)); }

// The compile as the corpus recorder keeps it (a custom reader is wrapped so what it returns is kept too).
class CorpusTap {
public:
    explicit CorpusTap(const CompileOptions &o) : m_options(o)
    {
        if (!CorpusRecorder::active() || !o.readFile) return;
        auto reads = m_reads;
        auto inner = o.readFile;
        m_options.readFile = [reads, inner](const std::string &path) {
            const auto d = inner(path);
            (*reads)[path] = d;
            return d;
        };
    }
    const CompileOptions &options() const { return m_options; }

    void record(const std::string &name, std::string_view source, const CompileOptions &given, const CompileResult &r) const
    {
        if (!CorpusRecorder::active()) return;
        CorpusRecorder::Compile c;
        c.name = name;
        c.source = std::string(source);
        c.target = given.target.id();
        c.includeRoot = given.includeRoot;
        c.payloadDir = given.payloadDir;
        c.defines = given.defines;
        c.customReader = bool(given.readFile);
        c.reads = *m_reads;
        for (const Diagnostic &d : r.diagnostics) c.diagnostics.push_back(d.toString());
        if (r.program) c.programJson = r.program->dump();
        CorpusRecorder::record(c);
    }

private:
    CompileOptions m_options;
    std::shared_ptr<std::map<std::string, std::optional<std::string>>> m_reads = std::make_shared<std::map<std::string, std::optional<std::string>>>();
};

CompileResult compileSource(const std::string &name, std::string_view source, const CompileOptions &given)
{
    const CorpusTap tap(given);
    const CompileOptions &o = tap.options();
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

CompileResult compileFile(const std::string &path, const CompileOptions &o)
{
    const auto text = base::Fs::readFile(path, 4 * 1024 * 1024);
    if (!text) {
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
    if (opts.includeRoot.empty()) opts.includeRoot = absolute.substr(0, absolute.rfind('/') == 0 ? 1 : absolute.rfind('/'));
    return compileSource(absolute, *text, opts);
}

std::vector<Diagnostic> lintSource(const std::string &name, std::string_view source, CompileOptions o)
{
    std::vector<Diagnostic> all;
    std::set<std::string> seen;
    for (const char *os : {"windows", "macos", "linux"}) {
        o.target = Target{os, "x64"};
        for (const Diagnostic &d : compileSource(name, source, o).diagnostics)
            if (seen.insert(d.toString()).second) all.push_back(d);
    }
    return all;
}

std::vector<Diagnostic> lintFile(const std::string &path, const CompileOptions &o)
{
    std::vector<Diagnostic> all;
    std::set<std::string> seen;
    for (const char *os : {"windows", "macos", "linux"}) {
        CompileOptions c = o;
        c.target = Target{os, "x64"};
        for (const Diagnostic &d : compileFile(path, c).diagnostics)
            if (seen.insert(d.toString()).second) all.push_back(d);
    }
    return all;
}

} // namespace updraft::uds
