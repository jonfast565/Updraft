// The runtime's observable behaviour, recorded once and replayed: every compiled program of the compile corpus that
// stays inside a sandbox is installed and uninstalled there, and what the run reports (trace events, details, message
// boxes, the result) and leaves on disk must match tests/uds/runtrace.jsonl.zst. It pins the interpreter while its
// internals move from Qt to std C++.
// To refresh (only when a change of behaviour is intended): UPDRAFT_UDS_RUNTRACE_RECORD=1 tst_uds_runtrace record
#include "CorpusSupport.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/core/QtText.h"
#include "updraft/uds/Interpreter.h"

#include "Test.h"
#include <QtCore>

#include <filesystem>
#include <set>

using namespace updraft;
using namespace updraft::test::corpus;
using base::Json;

namespace {

const QString kTraces = QStringLiteral(UDS_RUNTRACE_FILE);

// Writes everything a run tells its host as text lines.
class RecordingHost : public uds::Host {
public:
    QStringList lines;
    bool wantsTrace() const override { return true; }
    void trace(const uds::TraceEvent &e) override
    {
        const auto q = [](const std::string &s) { return QString::fromStdString(s); };
        QStringList changed;
        for (const auto &[k, v] : e.changed) changed << q(k) + u'=' + q(v);
        QStringList vars;
        for (const auto &[k, v] : e.vars) vars << q(k) + u'=' + q(v);
        QStringList args;
        for (const std::string &a : e.args) args << q(a);
        lines << QStringLiteral("T %1:%2 %3 %4 [%5] ok=%6 dry=%7 rows=%8..%9 err=%10 changed=[%11] vars=[%12]")
                     .arg(q(e.file), QString::number(e.line), q(e.kind), q(e.op), args.join(u'|'), QString::number(e.ok), QString::number(e.dryRun),
                          QString::number(e.journalRowsBefore), QString::number(e.journalRowsAfter))
                     .arg(q(e.error), changed.join(u'|'), vars.join(u'|'));
    }
    void detail(const std::string &line) override { lines << "D " + QString::fromStdString(line); }
    void progress(int i, int n, const std::string &d) override { lines << QStringLiteral("P %1/%2 %3").arg(i).arg(n).arg(QString::fromStdString(d)); }
    std::string messageBox(const std::string &type, const std::string &text, const std::string &sd) override
    {
        lines << QString::fromStdString("M " + type + ' ' + text + ' ' + sd);
        return sd;
    }
};

// Which programs can run here without reaching outside the sandbox or depending on this machine.
class Eligible {
public:
    static bool program(const uds::Program &p)
    {
        for (const uds::RequirementIR &r : p.requirements)
            if (r.kind != "check") return false;   // os, disk space, runtimes and commands read the machine
        for (const uds::SectionIR &s : p.sections)
            if (!code(s.code)) return false;
        for (const uds::Function &f : p.functions)
            if (!code(f.code)) return false;
        return true;
    }

private:
    static bool code(const std::vector<uds::Instr> &c)
    {
        // processes, services, the firewall, scheduled tasks, the clock and facts about this machine
        static const std::set<std::string> outside = {"Exec", "ExecWait", "ExecCapture", "ServiceInstall", "ServiceRemove", "ServiceStart",
                                                      "ServiceStop", "FirewallAllow", "FirewallRemove", "ScheduledTask", "ScheduledTaskRemove",
                                                      "Sleep", "ReadEnvStr", "CheckDiskSpace", "OSVersion", "IsUserAdmin"};
        for (const uds::Instr &in : c) {
            if (outside.count(in.op)) return false;
            for (const std::string &a : in.args)
                if (!insideText(a)) return false;
            for (const auto &[k, vs] : in.flags)
                for (const std::string &v : vs)
                    if (!insideText(v)) return false;
            if (!insideText(in.data.dump())) return false;
        }
        return true;
    }
    // Text that cannot name a place outside the sandbox: no absolute path, drive, home or parent folder.
    static bool insideText(const std::string &s)
    {
        if (s.starts_with('/') || s.starts_with('~') || s.starts_with('\\')) return false;
        for (const char *bad : {"..", ":\\", ":/", "\"/", "|/", " /", "=/"})
            if (s.find(bad) != std::string::npos) return false;
        return true;
    }
};

// Folders replaced by tokens, longest first.
class Tokens {
public:
    void add(const QString &from, const QString &to)
    {
        if (from.isEmpty()) return;
        // as written, canonical, and in Windows form (also escaped inside JSON)
        for (const QString &p : {from, QFileInfo(from).canonicalFilePath()}) {
            if (p.isEmpty()) continue;
            m_map.emplace_back(p, to);
            m_map.emplace_back(QString(p).replace(u'/', u'\\'), to);
            m_map.emplace_back(QString(p).replace(QStringLiteral("/"), QStringLiteral("\\\\")), to);
        }
        std::sort(m_map.begin(), m_map.end(), [](const auto &a, const auto &b) { return a.first.size() > b.first.size(); });
    }
    QString apply(QString s) const
    {
        for (const auto &[from, to] : m_map) s.replace(from, to);
        return s;
    }

private:
    std::vector<std::pair<QString, QString>> m_map;
};

// What a folder holds: type, permission bits, link target and a hash of each file (folder names tokenised inside).
// Snapshot lines name files in NFC: Qt created names in NFD on macOS and std::filesystem keeps the script's form, and
// the file system, not the installer, decides which one a lookup matches.
bool isSnapshotLine(const QString &l) { return l.startsWith(u"d ") || l.startsWith(u"f ") || l.startsWith(u"L "); }
QString snapshotForm(const QString &l) { return isSnapshotLine(l) ? l.normalized(QString::NormalizationForm_C) : l; }

QStringList snapshot(const QString &root, const Tokens &t)
{
    namespace fs = std::filesystem;
    QStringList out;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(root.toStdString(), ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        const fs::path p = it->path();
        const QString rel = QString::fromStdString(p.lexically_relative(root.toStdString()).generic_string()).normalized(QString::NormalizationForm_C);
        const fs::file_status st = fs::symlink_status(p, ec);
        const int mode = int(st.permissions()) & 07777;
        if (fs::is_symlink(st)) out << "L " + rel + " -> " + t.apply(QString::fromStdString(fs::read_symlink(p, ec).generic_string()));
        else if (fs::is_directory(st)) out << QStringLiteral("d %1 %2").arg(rel).arg(mode, 0, 8);
        else {
            const auto data = base::Fs::readFile(p.string(), 64 << 20);
            const QString text = t.apply(QString::fromStdString(data.value_or("<unreadable>")));
            out << QStringLiteral("f %1 %2 %3").arg(rel).arg(mode, 0, 8).arg(QString::fromStdString(base::Crypto::sha256Hex(text.toStdString())));
        }
    }
    out.sort();
    return out;
}

QStringList resultLines(const uds::RunResult &r)
{
    QStringList l;
    l << QStringLiteral("R ok=%1 cancelled=%2 crashed=%3 quit=%4 reboot=%5 rolledBack=%6 ops=%7 rows=%8")
             .arg(r.ok).arg(r.cancelled).arg(r.crashed).arg(r.quit).arg(r.rebootRequired).arg(r.rolledBack).arg(r.opsExecuted).arg(r.journalRows);
    l << "E " + QString::fromStdString(r.error) + " @ " + QString::fromStdString(r.errorFile) + u':' + QString::number(r.errorLine);
    Json rb = Json().set("ok", r.rollback.ok).set("undone", r.rollback.entriesUndone);
    Json w = Json::Array(), irr = Json::Array();
    for (const std::string &s : r.rollback.warnings) w.push(Json(s));
    for (const std::string &s : r.rollback.irreversible) irr.push(Json(s));
    rb.set("warnings", w).set("irreversible", irr);
    l << "B " + QString::fromStdString(rb.dump());
    l << "I " + QString::fromStdString(updraft::InstallLogEntry::toJson(r.installLog).dump());
    l << "W " + QtText::fromStd(r.warnings).join(u'|') << "U " + QtText::fromStd(r.followUps).join(u'|');
    return l;
}

// One program's install and uninstall in a fresh sandbox, as tokenised lines.
QStringList runOnce(const uds::Program &prog, const QString &payload, const QString &includeRoot)
{
    QTemporaryDir dir;
    const QString root = QFileInfo(dir.path()).canonicalFilePath();
    Tokens t;
    t.add(root, QStringLiteral("@ROOT@"));
    t.add(payload, QStringLiteral("@PAY@"));
    t.add(includeRoot, QStringLiteral("@INC@"));
    uds::RunOptions o;
    o.system = uds::SystemContext::sandbox(root.toStdString());
    o.payloadDir = QString(payload).toStdString();
    o.instDir = QString(root + "/app").toStdString();
    o.backupDir = QString(root + "/backup").toStdString();
    o.allowForeignTarget = true;
    o.maxSteps = 200000;
    RecordingHost host;
    o.host = &host;
    QStringList out{"== install"};
    const uds::RunResult r = uds::Interpreter::run(prog, o);
    out << host.lines << resultLines(r) << snapshot(root, t);
    host.lines.clear();
    out << "== uninstall";
    const uds::RunResult u = uds::Interpreter::uninstall(prog, r.installLog, o);
    out << host.lines << resultLines(u) << snapshot(root, t);
    for (QString &s : out) s = t.apply(s);
    return out;
}

// Short scripts aimed at the runtime's text rules: numbers, comparisons, loops, expansion, text files and paths with
// characters beyond ASCII. They run on every target the compiler knows.
class TrapScripts {
public:
    static QStringList all()
    {
        QStringList out;
        for (const QString &body : bodies())
            out << QStringLiteral("Product \"p\"\nName \"N\u00e9\"\nVersion \"1.2.3\"\nVar A\nVar B\nVar C\n"
                                  "Section \"s\" S1\n%1\nSectionEnd\n").arg(body);
        return out;
    }

private:
    static QStringList values()
    {
        return {"", "0", "1", "-1", "+5", " 7", "7 ", "0x10", "010", "1e3", "9223372036854775807", "9223372036854775808",
                "-9223372036854775808", QString(QChar(0x661)), QString(QChar(0xFF11)), "abc", QString::fromUtf8("\xC3\xA9"),
                QString::fromUtf8("\xF0\x9F\x98\x80"), "a b", "$$", "x$\\ty", "1.2.3", "1.10.0", "A", "a", QString::fromUtf8("\xC3\x9F"), "SS"};
    }
    static QString quoted(const QString &v) { return u'"' + v + u'"'; }
    static QStringList bodies()
    {
        QStringList b;
        const QStringList v = values();
        for (const QString &x : v)
            for (const QString &y : {QString("2"), QString("0"), QString("-1"), QString("x"), QString("9223372036854775807")})
                for (const char *op : {"+", "-", "*", "/", "%"})
                    b << QStringLiteral("IntOp $A %1 %2 %3\nDetailPrint \"[$A]\"").arg(quoted(x), op, quoted(y));
        for (const QString &x : v)
            for (const QString &y : v) {
                b << QStringLiteral("StrCmp %1 %2 eq ne\neq:\nDetailPrint \"eq\"\nGoto end\nne:\nDetailPrint \"ne\"\nend:").arg(quoted(x), quoted(y));
                QString ifs;
                for (const char *op : {"==", "!=", "<", "<=", ">", ">=", "V==", "V<", "V>="})
                    ifs += QStringLiteral("StrCpy $A %1\nStrCpy $B %2\n${If} $A %3 $B\nDetailPrint \"%3 yes\"\n${Else}\nDetailPrint \"%3 no\"\n${EndIf}\n")
                               .arg(quoted(x), quoted(y), QLatin1String(op));
                b << ifs;
            }
        for (const QString &x : {QString("1"), QString("3"), QString("-2"), QString(" 2"), QString("x"), QString("0x2")})
            for (const QString &y : {QString("3"), QString("1"), QString("0"), QString("y"), QString("2 ")})
                b << QStringLiteral("StrCpy $C 0\n${ForEach} $A %1 %2\nIntOp $C $C + 1\n${If} $C > 5\nGoto out\n${EndIf}\nDetailPrint \"$A\"\n${EndForEach}\nout:\nDetailPrint \"done $C\"")
                         .arg(quoted(x), quoted(y));
        b << "StrCpy $A \"v\u00e9\"\nDetailPrint \"$a ${A} $Ab $$INSTDIR $INSTALL_MODE ${NAME} $VERSION $PRODUCT\""
          << "StrCpy $A \"$INSTDIR\"\nStrCpy $B \"$A/$A\"\nDetailPrint \"$B\"\nDetailPrint \"$\\r$\\n$\\t$\\\"$\\'$\\`\"";
        for (const QString &x : v) {
            b << QStringLiteral("FileWrite \"$INSTDIR/t.txt\" %1\nFileWrite \"$INSTDIR/t.txt\" %1 /append\nFileReplace \"$INSTDIR/t.txt\" %1 \"<$\\r$\\n>\"").arg(quoted(x));
            b << QStringLiteral("WriteINIStr \"$INSTDIR/a.ini\" %1 %1 %1\nWriteINIStr \"$INSTDIR/a.ini\" \"S\" \"k\" %1\nReadINIStr $A \"$INSTDIR/a.ini\" \"s\" \"K\"\n"
                                "ReadINIStr $B \"$INSTDIR/a.ini\" %1 %1\nDetailPrint \"[$A][$B][$LASTERROR]\"\nDeleteINIStr \"$INSTDIR/a.ini\" %1 %1").arg(quoted(x));
            b << QStringLiteral("JsonSet \"$INSTDIR/a.json\" \"a.b[0]\" %1\nJsonSet \"$INSTDIR/a.json\" \"n\" \"json:%2\"\nJsonGet $A \"$INSTDIR/a.json\" \"a.b[0]\"\n"
                                "JsonGet $B \"$INSTDIR/a.json\" \"n\"\nDetailPrint \"[$A][$B][$LASTERROR]\"").arg(quoted(x), x);
            b << QStringLiteral("SetOutPath \"$INSTDIR/%1\"\nFileWrite \"x.txt\" \"1\"\nCreateDirectory \"$OUTDIR/d%1\"\nRename \"$OUTDIR/x.txt\" \"$OUTDIR/X%1.txt\"\n"
                                "CopyFiles \"$OUTDIR/X%1.txt\" \"$INSTDIR/copy\"\nIfFileExists \"$INSTDIR/copy/X%1.txt\" yes no\nyes:\nDetailPrint \"yes\"\nno:\nDelete \"$OUTDIR/X%1.txt\"").arg(x);
        }
        for (const QString &m : {QString("755"), QString("0644"), QString("4755"), QString("u+x"), QString("999"), QString(""), QString("7777")})
            b << QStringLiteral("FileWrite \"$INSTDIR/m\" \"x\"\nChmod \"$INSTDIR/m\" \"%1\"\nSymlink \"m\" \"$INSTDIR/l\"\nRMDir /r \"$INSTDIR/nope\"").arg(m);
        b << "MessageBox MB_YESNO \"q\" /SD IDNO IDYES y IDNO n\ny:\nDetailPrint \"y\"\nn:\nDetailPrint \"n\""
          << "EnvSet user \"A_B\" \"$INSTDIR\"\nEnvPathAppend user \"$INSTDIR/bin\"\nEnvPathPrepend user \"$INSTDIR/sbin\"\nEnvPathRemove user \"$INSTDIR/bin\"";
        return b;
    }
};

// A program with the folders of this replay, its key in the recording, and whether it may run here.
struct Candidate {
    std::string key;
    std::optional<uds::Program> program;
    QString payload, includeRoot;

    static Candidate of(const Json &r, Trees &trees, const Corpus &c)
    {
        Candidate k;
        if (!r["program"].isString()) return k;
        const Replay p = Replay::prepare(r, trees, c);
        std::string text = r["program"].asString();
        k.key = base::Crypto::sha256Hex(r["target"].asString() + "\n" + text + "\n" + r["payloadTree"].dump());
        k.payload = QString::fromStdString(p.options.payloadDir);
        k.includeRoot = QString::fromStdString(p.options.includeRoot);
        QString filled = QString::fromStdString(text).replace("@PAY@", k.payload).replace("@INC@", k.includeRoot);
        k.program = uds::Program::parse(filled.toStdString());
        if (k.program && !Eligible::program(*k.program)) k.program.reset();
        return k;
    }
    static Candidate ofScript(const std::string &source, const std::string &target)
    {
        Candidate k;
        uds::CompileOptions o;
        o.target = *uds::Target::parse(target);
        const uds::CompileResult r = uds::compileSource("trap.uds", source, o);
        if (!r.program) return k;
        k.key = base::Crypto::sha256Hex("trap\n" + target + "\n" + r.program->dump());
        if (Eligible::program(*r.program)) k.program = r.program;
        return k;
    }
};

// Everything the oracle runs: the corpus programs, then the trap scripts on each target.
std::vector<std::pair<QString, Candidate>> candidates(const Corpus &c, Trees &trees)
{
    std::vector<std::pair<QString, Candidate>> out;
    for (const Json &r : c.records) out.emplace_back(q(r, "name"), Candidate::of(r, trees, c));
    for (const QString &s : TrapScripts::all())
        for (const char *t : {"linux-x64", "windows-x64", "macos-arm64"}) out.emplace_back(s.left(300), Candidate::ofScript(s.toStdString(), t));
    return out;
}

bool isPrivate(QString s)
{
    s.remove(QStringLiteral("@ROOT@/home/"));
    for (const char *p : {"/Users/", "/home/", "/var/folders/", "/private/", "C:\\Users"})
        if (s.contains(QLatin1String(p))) return true;
    return false;
}

} // namespace

class TstUdsRunTrace : public QObject {
public:
    void record()
    {
        if (qEnvironmentVariable("UPDRAFT_UDS_RUNTRACE_RECORD").isEmpty()) UPDRAFT_SKIP("set UPDRAFT_UDS_RUNTRACE_RECORD=1 to record the runtime traces again");
        Corpus c;
        QString why;
        REQUIRE_MESSAGE(readCorpus(&c, &why), qPrintable(why));
        Trees trees(c);
        std::map<std::string, QStringList> runs;
        int unstable = 0, leaky = 0;
        for (const auto &[name, k] : candidates(c, trees)) {
            if (!k.program || runs.count(k.key)) continue;
            const QStringList a = runOnce(*k.program, k.payload, k.includeRoot), b = runOnce(*k.program, k.payload, k.includeRoot);
            if (a != b) { ++unstable; continue; }
            if (isPrivate(a.join(u'\n'))) { ++leaky; continue; }
            runs[k.key] = a;
        }
        std::string text;
        for (const auto &[key, lines] : runs) {
            Json l = Json::Array();
            for (const QString &s : lines) l.push(Json(s.toStdString()));
            text += Json().set("key", key).set("lines", l).dump() + "\n";
        }
        REQUIRE(base::Fs::writeFileAtomic(kTraces.toStdString(), pkg::ZstdCompressor::compress(text, 19), base::Fs::Access::KeepOrShared));
        qInfo("recorded %zu runs; left out %d that differ between two runs and %d that name a home or temp folder", runs.size(), unstable, leaky);
    }

    void replaysEveryRecordedRun()
    {
        QFile f(kTraces);
        REQUIRE_MESSAGE(f.open(QIODevice::ReadOnly), qPrintable(kTraces));
        const QByteArray packed = f.readAll();
        std::string text;
        pkg::ZstdDecompressor z;
        REQUIRE((!z.feed(std::string_view(packed.constData(), std::size_t(packed.size())), [&](std::string_view d) { text.append(d); return true; }) && z.finished()));
        std::map<std::string, QStringList> want;
        for (const std::string &line : base::Text::split(text, '\n')) {
            if (line.empty()) continue;
            const auto j = Json::parse(line);
            REQUIRE(j);
            QStringList l;
            for (const Json &s : (*j)["lines"].array()) l << snapshotForm(QString::fromStdString(s.asString()));
            want[(*j)["key"].asString()] = l;
        }
        REQUIRE(want.size() > 300);
        Corpus c;
        QString why;
        REQUIRE_MESSAGE(readCorpus(&c, &why), qPrintable(why));
        Trees trees(c);
        std::set<std::string> seen;
        int failures = 0;
        for (const auto &[name, k] : candidates(c, trees)) {
            const auto w = want.find(k.key);
            if (!k.program || w == want.end() || !seen.insert(k.key).second) continue;
            const QStringList have = runOnce(*k.program, k.payload, k.includeRoot);
            if (have == w->second) continue;
            if (++failures > 5) continue;
            qsizetype i = 0;
            while (i < have.size() && i < w->second.size() && have[i] == w->second[i]) ++i;
            qWarning().noquote() << "RUN DIFFERS" << name << "at line" << i << "\n want:" << w->second.value(i) << "\n have:" << have.value(i);
        }
        UPDRAFT_COMPARE(seen.size(), want.size());
        UPDRAFT_COMPARE(failures, 0);
    }
};

UPDRAFT_CASE(TstUdsRunTrace, record)
UPDRAFT_CASE(TstUdsRunTrace, replaysEveryRecordedRun)
