#include "updraft/uds/Preprocessor.h"
#include "updraft/uds/Lexer.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

namespace updraft::uds {

namespace {
constexpr int kMaxIncludeDepth = 16;
constexpr int kMaxMacroDepth = 16;
constexpr int kMaxLines = 200000;
constexpr qint64 kMaxFileBytes = 4 * 1024 * 1024;
constexpr int kMaxLineChars = 65536;

const QSet<QString> &reserved()
{
    static const QSet<QString> s = {"If", "ElseIf", "Else", "EndIf", "While", "EndWhile", "ForEach", "EndForEach",
                                    "IsWindows", "IsMacOS", "IsLinux", "FileExists", "DirExists", "Silent"};
    return s;
}

struct Macro {
    QStringList params;
    struct L { QString text; int file; int line; };
    QList<L> body;
};

struct CondFrame {
    bool parentActive;
    bool active;     // this branch emits
    bool taken;      // some branch already taken
    bool seenElse = false;
    int line;
};

class Processor {
public:
    Processor(const PreprocessOptions &o, PreprocessResult &r) : opts(o), res(r) { res.defines = o.defines; }

    void run(const QString &name, const QByteArray &src)
    {
        const int idx = addFile(name, -1, 0);
        processText(idx, decode(src), 0);
        if (!conds.isEmpty())
            error(idx, conds.last().line, 1, QStringLiteral("!if without matching !endif"));
        if (collecting)
            error(macroFile, macroLine, 1, QStringLiteral("!macro '%1' without matching !macroend").arg(macroName));
    }

private:
    const PreprocessOptions &opts;
    PreprocessResult &res;
    QMap<QString, Macro> macros;
    QList<CondFrame> conds;
    bool collecting = false;
    QString macroName;
    Macro macroDef;
    int macroFile = 0, macroLine = 0;
    int totalLines = 0;
    bool aborted = false;

    int addFile(const QString &name, int parent, int parentLine)
    {
        res.files.append({name, parent, parentLine});
        return int(res.files.size()) - 1;
    }
    void error(int file, int line, int col, const QString &msg)
    {
        res.diagnostics.append(res.make(file, line, col, Diagnostic::Severity::Error, msg));
    }
    void warn(int file, int line, int col, const QString &msg)
    {
        res.diagnostics.append(res.make(file, line, col, Diagnostic::Severity::Warning, msg));
    }
    bool active() const { return conds.isEmpty() || conds.last().active; }

    static QString decode(const QByteArray &b)
    {
        QByteArray d = b;
        if (d.startsWith("\xEF\xBB\xBF")) d.remove(0, 3);
        return QString::fromUtf8(d);
    }

    QString substitute(const QString &line, int file, int ln)
    {
        QString cur = line;
        for (int pass = 0; pass < 8; ++pass) {
            QString out;
            bool changed = false;
            for (qsizetype i = 0; i < cur.size(); ++i) {
                if (cur[i] == u'$' && i + 1 < cur.size() && cur[i + 1] == u'{') {
                    const qsizetype end = cur.indexOf(u'}', i + 2);
                    if (end > 0) {
                        const QString name = cur.mid(i + 2, end - i - 2);
                        if (!reserved().contains(name) && res.defines.contains(name)) {
                            out += res.defines.value(name);
                            i = end;
                            changed = true;
                            continue;
                        }
                    }
                } else if (cur[i] == u'$' && i + 1 < cur.size() && cur[i + 1] == u'$') {
                    out += cur.mid(i, 2); // keep $$ intact
                    ++i;
                    continue;
                }
                out += cur[i];
            }
            cur = out;
            if (!changed) return cur;
        }
        error(file, ln, 1, QStringLiteral("define substitution did not converge (recursive !define?)"));
        return cur;
    }

    void emitLine(const QString &text, int file, int line, int off)
    {
        if (++totalLines > kMaxLines) {
            if (!aborted) error(file, line, 1, QStringLiteral("script expands to more than %1 lines").arg(kMaxLines));
            aborted = true;
            return;
        }
        if (!text.trimmed().isEmpty())
            res.lines.append({text.trimmed(), file, line, off});
    }

    std::optional<QByteArray> loadInclude(const QString &fromName, const QString &target, QString *resolved, QString *err)
    {
        if (opts.includeRoot.isEmpty()) {
            *err = QStringLiteral("!include is not available here (no include root)");
            return std::nullopt;
        }
        const QString base = QFileInfo(fromName).path();
        QString path = QDir::cleanPath((QFileInfo(target).isAbsolute() ? QString() : base + u'/') + target);
        const QString root = QDir::cleanPath(opts.includeRoot);
        if (opts.readFile) {
            if (!(path + u'/').startsWith(root + u'/') && !path.startsWith(root + u'/')) {
                *err = QStringLiteral("include '%1' is outside the include root").arg(target);
                return std::nullopt;
            }
            *resolved = path;
            auto d = opts.readFile(path);
            if (!d) *err = QStringLiteral("cannot read include '%1'").arg(target);
            return d;
        }
        const QFileInfo fi(path);
        const QString canon = fi.canonicalFilePath();
        const QString canonRoot = QFileInfo(root).canonicalFilePath();
        if (canon.isEmpty()) {
            *err = QStringLiteral("cannot find include '%1'").arg(target);
            return std::nullopt;
        }
        if (!canon.startsWith(canonRoot + u'/')) {
            *err = QStringLiteral("include '%1' is outside the include root").arg(target);
            return std::nullopt;
        }
        QFile f(canon);
        if (f.size() > kMaxFileBytes || !f.open(QIODevice::ReadOnly)) {
            *err = QStringLiteral("cannot read include '%1' (missing or larger than 4 MiB)").arg(target);
            return std::nullopt;
        }
        *resolved = canon;
        return f.readAll();
    }

    void processText(int file, const QString &text, int depth)
    {
        const QStringList physical = text.split(u'\n');
        bool inBlock = false;
        QString pending;
        int pendingLine = 0;
        int pendingOff = 0;
        for (int i = 0; i < physical.size() && !aborted; ++i) {
            QString raw = physical[i];
            if (raw.endsWith(u'\r')) raw.chop(1);
            if (raw.size() > kMaxLineChars) {
                error(file, i + 1, 1, QStringLiteral("line longer than %1 characters").arg(kMaxLineChars));
                continue;
            }
            const QString stripped = stripComments(raw, &inBlock);
            if (pending.isEmpty()) {
                pendingLine = i + 1;
                pendingOff = 0;
                while (pendingOff < stripped.size() && stripped[pendingOff].isSpace()) ++pendingOff;
            }
            if (endsWithContinuation(stripped)) {
                QString t = stripped.trimmed();
                t.chop(1);
                pending += t + u' ';
                continue;
            }
            const QString logical = pending + stripped;
            pending.clear();
            handleLine(file, pendingLine, pendingOff, logical, depth);
        }
        if (!pending.isEmpty()) handleLine(file, pendingLine, pendingOff, pending, depth);
        if (inBlock)
            error(file, int(physical.size()), 1, QStringLiteral("unterminated /* comment"));
    }

    // Lines that only affect conditional state while skipping.
    bool handleConditionalWhileInactive(const QString &first)
    {
        return first == u"!if" || first == u"!ifdef" || first == u"!ifndef" || first == u"!else" || first == u"!endif";
    }

    void handleLine(int file, int ln, int off, const QString &logical, int depth)
    {
        const QString t = logical.trimmed();
        if (t.isEmpty()) return;

        if (collecting) {
            if (t.startsWith(u"!macroend")) {
                macros.insert(macroName.toLower(), macroDef);
                collecting = false;
            } else if (t.startsWith(u"!macro ")) {
                error(file, ln, 1, QStringLiteral("nested !macro is not supported"));
            } else {
                macroDef.body.append({t, file, ln});
            }
            return;
        }

        const QString first = t.section(QRegularExpression(QStringLiteral("\\s")), 0, 0).toLower();
        if (!active() && !handleConditionalWhileInactive(first)) return;

        if (!t.startsWith(u'!')) {
            emitLine(substitute(t, file, ln), file, ln, off);
            return;
        }

        const QString line = (first == u"!ifdef" || first == u"!ifndef" || first == u"!undef" || first == u"!macro"
                              || first == u"!else" || first == u"!endif")
                                 ? t
                                 : substitute(t, file, ln);
        QString tokErr;
        const QList<Token> toks = tokenize(line, &tokErr);
        if (!tokErr.isEmpty()) {
            error(file, ln, 1, tokErr);
            return;
        }
        const QString cmd = toks[0].text.toLower();
        auto arg = [&](int i) { return i < toks.size() ? toks[i].text : QString(); };

        if (cmd == u"!define") {
            if (toks.size() < 2) { error(file, ln, 1, QStringLiteral("!define needs a name")); return; }
            const QString name = arg(1);
            if (reserved().contains(name)) { error(file, ln, toks[1].col, QStringLiteral("'%1' is a reserved constant name").arg(name)); return; }
            QString val = toks.size() == 2 ? QStringLiteral("1") : QString();
            for (int i = 2; i < toks.size(); ++i) val += (i > 2 ? u" " : u"") + toks[i].text;
            res.defines.insert(name, val);
        } else if (cmd == u"!undef") {
            res.defines.remove(arg(1));
        } else if (cmd == u"!ifdef" || cmd == u"!ifndef") {
            const bool parent = active();
            const bool defined = res.defines.contains(arg(1));
            const bool cond = cmd == u"!ifdef" ? defined : !defined;
            conds.append({parent, parent && cond, parent && cond, false, ln});
        } else if (cmd == u"!if") {
            const bool parent = active();
            bool cond = false;
            if (parent) {
                if (toks.size() == 4 && (arg(2) == u"==" || arg(2) == u"!="))
                    cond = (arg(1) == arg(3)) == (arg(2) == u"==");
                else if (toks.size() == 2)
                    cond = !arg(1).isEmpty() && arg(1) != u"0";
                else
                    error(file, ln, 1, QStringLiteral("!if expects: !if value | !if a == b | !if a != b"));
            }
            conds.append({parent, parent && cond, parent && cond, false, ln});
        } else if (cmd == u"!else") {
            if (conds.isEmpty() || conds.last().seenElse) { error(file, ln, 1, QStringLiteral("!else without !if")); return; }
            CondFrame &f = conds.last();
            f.seenElse = true;
            f.active = f.parentActive && !f.taken;
            f.taken = f.taken || f.active;
        } else if (cmd == u"!endif") {
            if (conds.isEmpty()) { error(file, ln, 1, QStringLiteral("!endif without !if")); return; }
            conds.removeLast();
        } else if (cmd == u"!include") {
            if (depth >= kMaxIncludeDepth) { error(file, ln, 1, QStringLiteral("includes nested deeper than %1").arg(kMaxIncludeDepth)); return; }
            if (toks.size() != 2) { error(file, ln, 1, QStringLiteral("!include expects one file name")); return; }
            QString resolved, err;
            const auto data = loadInclude(res.files[file].name, arg(1), &resolved, &err);
            if (!data) { error(file, ln, toks[1].col, err); return; }
            // cycle check
            for (int f = file; f >= 0; f = res.files[f].parent)
                if (res.files[f].name == resolved) { error(file, ln, 1, QStringLiteral("include cycle: %1").arg(resolved)); return; }
            const int idx = addFile(resolved, file, ln);
            processText(idx, decode(*data), depth + 1);
        } else if (cmd == u"!macro") {
            if (toks.size() < 2) { error(file, ln, 1, QStringLiteral("!macro needs a name")); return; }
            collecting = true;
            macroName = arg(1);
            macroDef = Macro();
            for (int i = 2; i < toks.size(); ++i) macroDef.params << toks[i].text;
            macroFile = file;
            macroLine = ln;
        } else if (cmd == u"!macroend") {
            error(file, ln, 1, QStringLiteral("!macroend without !macro"));
        } else if (cmd == u"!insertmacro") {
            insertMacro(file, ln, off, toks, depth);
        } else if (cmd == u"!error") {
            error(file, ln, 1, arg(1));
        } else if (cmd == u"!warning") {
            warn(file, ln, 1, arg(1));
        } else {
            error(file, ln, toks[0].col, QStringLiteral("unknown preprocessor directive '%1'").arg(toks[0].text));
        }
    }

    int macroDepth = 0;
    void insertMacro(int file, int ln, int off, const QList<Token> &toks, int depth)
    {
        if (toks.size() < 2) { error(file, ln, 1, QStringLiteral("!insertmacro needs a macro name")); return; }
        const auto it = macros.constFind(toks[1].text.toLower());
        if (it == macros.cend()) { error(file, ln, toks[1].col, QStringLiteral("undefined macro '%1'").arg(toks[1].text)); return; }
        if (toks.size() - 2 != it->params.size()) {
            error(file, ln, 1, QStringLiteral("macro '%1' takes %2 argument(s), got %3").arg(toks[1].text).arg(it->params.size()).arg(toks.size() - 2));
            return;
        }
        if (macroDepth >= kMaxMacroDepth) { error(file, ln, 1, QStringLiteral("macros nested deeper than %1").arg(kMaxMacroDepth)); return; }
        ++macroDepth;
        for (const auto &bl : it->body) {
            QString text = bl.text;
            for (int p = 0; p < it->params.size(); ++p)
                text.replace(QStringLiteral("${%1}").arg(it->params[p]), toks[2 + p].text);
            handleLine(bl.file, bl.line, off, text, depth);
        }
        --macroDepth;
    }
};
} // namespace

bool isReservedConstant(const QString &name) { return reserved().contains(name); }

Diagnostic PreprocessResult::make(int file, int line, int col, Diagnostic::Severity sev, const QString &msg) const
{
    Diagnostic d;
    d.severity = sev;
    d.file = file >= 0 && file < files.size() ? files[file].name : QString();
    d.line = line;
    d.col = col;
    d.message = msg;
    if (file >= 0 && file < files.size())
        for (int f = file; files[f].parent >= 0; f = files[f].parent)
            d.includedFrom << QStringLiteral("%1:%2").arg(files[files[f].parent].name).arg(files[f].parentLine);
    return d;
}

PreprocessResult preprocess(const QString &mainName, const QByteArray &mainSource, const PreprocessOptions &opts)
{
    PreprocessResult r;
    Processor p(opts, r);
    p.run(mainName, mainSource);
    return r;
}

} // namespace updraft::uds
