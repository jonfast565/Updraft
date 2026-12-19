#include "updraft/core/QtJson.h"
#include "updraft/core/QtText.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/StateJournalSink.h"
#include "updraft/core/Crypto.h"

#include "../support/TestUtil.h"
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

using namespace updraft;
using namespace updraft::uds;

namespace {

QString hostTarget()
{
#if defined(Q_OS_MACOS)
    return QStringLiteral("macos-arm64");
#elif defined(Q_OS_LINUX)
    return QStringLiteral("linux-x64");
#else
    return QStringLiteral("windows-x64");
#endif
}

using updraft::test::snapshot;

struct RecordingHost : Host {
    QStringList lines;
    QList<QPair<int, int>> progressCalls;
    QString boxAnswer;
    int cancelAfter = -1;
    int calls = 0;
    void detail(const std::string &l) override { lines << QString::fromStdString(l); }
    void progress(int i, int n, const std::string &) override { progressCalls << qMakePair(i, n); }
    struct Step { qint64 done, total; QString item; };
    QList<Step> steps;
    void stepProgress(std::int64_t d, std::int64_t t, const std::string &item) override { steps << Step{d, t, QString::fromStdString(item)}; }
    std::string messageBox(const std::string &, const std::string &, const std::string &sd) override { return boxAnswer.isEmpty() ? sd : boxAnswer.toStdString(); }
    bool cancelled() override { return cancelAfter >= 0 && calls++ >= cancelAfter; }
};

} // namespace

class TstUdsRun : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    QString root, payload;

    Program compile(const QString &src, QStringList *msgs = nullptr)
    {
        CompileOptions o;
        o.target = *Target::parse(hostTarget().toStdString());
        o.payloadDir = updraft::test::u8(updraft::test::u8(payload));
        const auto r = compileSource("t.uds", updraft::test::u8(src.toUtf8()), o);
        if (msgs) for (const auto &d : r.diagnostics) *msgs << QString::fromStdString(d.toString());
        if (!r.ok()) {
            QStringList l;
            for (const auto &d : r.diagnostics) l << QString::fromStdString(d.toString());
            QTest::qFail(qPrintable("script did not compile:\n" + l.join('\n')), __FILE__, __LINE__);
            return Program{};
        }
        return *r.program;
    }

    // Sandboxed options; INSTDIR lives in the sandbox as well.
    RunOptions options(const QString &sandbox)
    {
        RunOptions o;
        o.system = SystemContext::sandbox(sandbox.toStdString());
        o.payloadDir = updraft::test::u8(payload);
        o.instDir = updraft::test::u8(sandbox + "/app");
        o.backupDir = updraft::test::u8(sandbox + "/backup");
        return o;
    }

    static const char *kScript;

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        root = QFileInfo(m_dir.path()).canonicalFilePath();
        payload = root + "/payload";
        QVERIFY(updraft::test::writeFile(payload + "/bin/app", "#!/bin/sh\necho hi\n", QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        QVERIFY(updraft::test::writeFile(payload + "/bin/lib/data.bin", QByteArray(5000, 'd')));
        QVERIFY(updraft::test::writeFile(payload + "/config.ini", "[core]\nname=x\n"));
        QVERIFY(updraft::test::writeFile(payload + "/README.txt", "readme\n"));
        QDir().mkpath(payload + "/empty/sub");
        QVERIFY(Interpreter::missingImplementations().empty());
    }

    // ---------- Requires ----------
    void requirementsAreCheckedBeforeAnything()
    {
        QVERIFY(updraft::test::writeFile(payload + "/prereq/vc_redist.exe", "MZ fake"));
        auto script = [](const QString &reqs) {
            return QStringLiteral("Name \"R\"\nVersion 1.0.0\nInstallDir \"$TEMP/r\"\n%1\nSection \"s\"\n  CreateDirectory \"$INSTDIR/d\"\nSectionEnd\n"
                                  "Function Ok\n  Return\nFunctionEnd\n"
                                  "Function No\n  Abort \"Close the other app first.\"\nFunctionEnd\n").arg(reqs);
        };
        const QString os = hostTarget().section('-', 0, 0);
        auto run = [&](const QString &name, const QString &reqs, const QByteArray &machine, RecordingHost *h = nullptr) {
            const QString sb = root + "/req-" + name;
            if (!machine.isEmpty()) updraft::test::writeFile(sb + "/sys/prereqs.json", machine);
            RunOptions o = options(sb);
            RecordingHost local;
            o.host = h ? h : &local;
            return Interpreter::run(compile(script(reqs)), o);
        };
        // met: os, disk, runtime (registry-free names come from prereqs.json in a sandbox), command, check
        RunResult r = run("met", QStringLiteral("Requires os \"%1>=10\" \"amiga\"\nRequires diskspace 1MB\nRequires runtime dotnet \"8.0\"\n"
                                                "Requires command \"python3>=3.10\"\nRequires check Ok").arg(os == "macos" ? "macos" : os).replace("\"amiga\"", "\"linux\""),
                          R"({"os":{"version":"14.2"},"free_bytes":5000000,"commands":{"python3 --version":"Python 3.11.2","dotnet --list-runtimes":"Microsoft.NETCore.App 8.0.4 [/x]\nMicrosoft.NETCore.App 9.0.1 [/x]"}})");
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QVERIFY(QFileInfo(root + "/req-met/app/d").isDir());

        // unmet: every message at once, and nothing ran
        r = run("unmet", QStringLiteral("Requires os \"%1>=99\"\nRequires diskspace 10GB\nRequires runtime dotnet \"10.0\"\nRequires command \"python3>=3.12\"\nRequires check No").arg(os),
                R"({"os":{"version":"14.2"},"free_bytes":5000000,"commands":{"python3 --version":"Python 3.11.2","dotnet --list-runtimes":"Microsoft.NETCore.App 9.0.1 [/x]"}})");
        QVERIFY(!r.ok);
        for (const char *needle : {"99 or later", "Not enough disk space", "dotnet 10.0 is required but not installed", "python3 3.12 or later is required; 3.11.2 was found",
                                   "Close the other app first."})
            QVERIFY2(updraft::test::q(r.error).contains(QLatin1String(needle)), qPrintable(updraft::test::q(r.error)));
        QVERIFY(!QFileInfo::exists(root + "/req-unmet/app/d"));
        QCOMPARE(r.journalRows, 0);

        // a bundled installer runs only when needed; it is journaled as irreversible
        const QString vc = "Requires runtime vcredist-x64 \"14.38\" /installer \"prereq/vc_redist.exe\" /args \"/install /quiet /norestart\"";
        RecordingHost h1;
        r = run("inst", vc, "{}", &h1);
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QVERIFY(h1.lines.join('\n').contains("would run prereq/vc_redist.exe /install /quiet /norestart"));
        RecordingHost h2;
        r = run("inst", vc, {}, &h2);   // same machine again: already there
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QVERIFY(!h2.lines.join('\n').contains("would run"));
        QVERIFY(h2.lines.join('\n').contains("Requirement: vcredist-x64 14.38 (14.38)"));

        // the fake Windows registry is where vcredist is found (as on a real Windows)
        QVERIFY(updraft::test::writeFile(root + "/req-reg/sys/registry.json",
                R"({"hklm\\software\\microsoft\\visualstudio\\14.0\\vc\\runtimes\\x64":{"installed":{"t":"dword","v":"1"},"version":{"t":"sz","v":"v14.40.33810.00"}}})"));
        r = run("reg", "Requires runtime vcredist-x64 \"14.38\"", {});
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));

        // a failing installer stops the run before any op; 3010 means "done, restart needed"
        r = run("fail", vc, R"({"installer_exit":{"vcredist-x64":1603}})");
        QVERIFY(!r.ok);
        QVERIFY2(updraft::test::q(r.error).contains("failed (exit code 1603)"), qPrintable(updraft::test::q(r.error)));
        QVERIFY(!QFileInfo::exists(root + "/req-fail/app/d"));
        r = run("reboot", vc, R"({"installer_exit":{"vcredist-x64":3010}})");
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QVERIFY(r.rebootRequired);

        // checkRequirements: the same answers without running anything
        RunOptions o = options(root + "/req-unmet");
        const auto st = Interpreter::checkRequirements(compile(script(vc + "\nRequires diskspace 10GB")), o);
        QCOMPARE(st.size(), 2);
        QVERIFY(!st[0].met && st[0].willInstall);
        QVERIFY(!st[1].met && !st[1].willInstall);
    }

    // ---------- tracing ----------
    void traceReportsEachInstruction()
    {
        struct TraceHost : Host {
            bool on = true;
            QList<TraceEvent> events;
            bool wantsTrace() const override { return on; }
            void trace(const TraceEvent &e) override { events << e; }
        } host;
        const Program p = compile(R"(Name "T"
Version 1.0.0
InstallDir "$TEMP/t"
Var A
Section "s"
  StrCpy $A "one"
  ${If} $A == "two"
    StrCpy $A "never"
  ${EndIf}
  CreateDirectory "$INSTDIR/d"
  Rename "$INSTDIR/missing" "$INSTDIR/x"
SectionEnd
)");
        RunOptions o = options(root + "/trace");
        o.host = &host;
        const RunResult r = Interpreter::run(p, o);
        QVERIFY(!r.ok && r.rolledBack);
        QStringList seen;
        for (const TraceEvent &e : host.events) seen << QStringLiteral("%1:%2:%3:%4").arg(e.line).arg(QString::fromStdString(e.op)).arg(e.ok).arg(e.journalRowsAfter - e.journalRowsBefore);
        QCOMPARE(seen, QStringList({"6:StrCpy:1:0", "7:If:0:0", "10:CreateDirectory:1:1", "11:Rename:0:0"}));
        QVERIFY((host.events[0].changed == std::vector<std::pair<std::string, std::string>>{{"A", "one"}}));
        QCOMPARE(host.events[0].file, std::string("t.uds"));
        QVERIFY(host.events[0].vars.empty());
        QCOMPARE(host.events[3].vars.at("A"), std::string("one"));   // all variables at the failure
        QVERIFY(host.events[3].error.find("does not exist") != std::string::npos);

        // off: no events (and no per-op snapshot)
        host.events.clear();
        host.on = false;
        RunOptions o2 = options(root + "/trace2");
        o2.host = &host;
        Interpreter::run(p, o2);
        QVERIFY(host.events.isEmpty());
    }

    // ---------- locked files ----------
    void lockedFileIsMovedAsideAndRemovedAfterRestart()
    {
        const QString sb = root + "/locked1";
        const Program p = compile(kScript);
        const QString target = sb + "/app/README.txt";
        QVERIFY(updraft::test::writeFile(target, "old running binary"));
        RunOptions o = options(sb);
        o.fault.busyPaths.push_back(target.toStdString());
        const RunResult r = Interpreter::run(p, o);
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QVERIFY(r.rebootRequired);
        QVERIFY(QFileInfo(target + ".updraft-old-1").exists());          // old copy parked, still "locked"
        QCOMPARE(QFile(target + ".updraft-old-1").size(), qint64(18));
        QCOMPARE(QFile(target).size(), qint64(7));   // "readme\n"                              // the new content is in place
        QStringList kinds;
        for (const auto &e : r.installLog) if (e.kind == "pending_delete") kinds << QString::fromStdString(e.target);
        QCOMPARE(kinds, QStringList{target + ".updraft-old-1"});

        // uninstall while still locked: the leftover stays (needs a restart) and the run reports it
        RunOptions u = options(sb);
        u.fault.busyPaths = {target.toStdString(), (target + ".updraft-old-1").toStdString()};
        const RunResult un = Interpreter::uninstall(p, r.installLog, u);
        QVERIFY2(un.ok, qPrintable(updraft::test::q(un.error)));
        QVERIFY(un.rebootRequired);
        QVERIFY(QFileInfo(target + ".updraft-old-1").exists());
        QVERIFY(!QFileInfo(target).exists());

        // once nothing holds it, the pending delete is swept
        const RunResult un2 = Interpreter::uninstall(p, r.installLog, options(sb));
        QVERIFY2(un2.ok, qPrintable(updraft::test::q(un2.error)));
        QVERIFY(!QFileInfo(target + ".updraft-old-1").exists());
    }

    void failureAfterALockedSwapRestoresTheOriginalAndLeavesNoLeftovers()
    {
        const QString sb = root + "/locked2";
        const Program p = compile(kScript);
        const QString target = sb + "/app/README.txt";
        QVERIFY(updraft::test::writeFile(target, "old running binary"));
        const auto before = snapshot(sb);
        const RunResult dry = Interpreter::run(p, [&] { auto o = options(root + "/locked2-dry"); return o; }());
        QVERIFY(dry.ok);
        for (int k = 0; k < dry.opsExecuted; ++k) {
            RunOptions o = options(sb);
            o.fault.busyPaths.push_back(target.toStdString());
            o.fault.failAtOp = k;
            const RunResult r = Interpreter::run(p, o);
            QVERIFY2(!r.ok, qPrintable(QString::number(k)));
            QVERIFY2(r.rolledBack, qPrintable(QString::number(k)));
            QCOMPARE(snapshot(sb), before);                               // original content back, no *.updraft-old-* left
        }
    }

    // ---------- basics ----------
    void installsFilesWithModesAndLog()
    {
        const QString sb = root + "/s1";
        const Program p = compile(kScript);
        RecordingHost host;
        RunOptions o = options(sb);
        o.host = &host;
        const RunResult r = Interpreter::run(p, o);
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
#ifndef Q_OS_WIN
        QVERIFY(QFileInfo(sb + "/app/bin/app").isExecutable());
#endif
        QCOMPARE(QFile(sb + "/app/bin/lib/data.bin").size(), 5000);
        QVERIFY(QFileInfo(sb + "/app/empty/sub").isDir());
        QVERIFY(!QDir(sb + "/backup").exists()); // pruned after commit
        QVERIFY(host.lines.contains("Section: Core"));
        QVERIFY(!r.installLog.empty());
        QSet<QString> files;
        for (const auto &e : r.installLog) if (e.kind == "file") files << QString::fromStdString(e.target);
        QVERIFY(files.contains(sb + "/app/bin/app"));
        QVERIFY(files.contains(sb + "/app/settings.json"));
        QVERIFY(files.contains(sb + "/app/hello.txt"));
        // progress was reported and stays within bounds
        QVERIFY(!host.progressCalls.isEmpty());
        for (const auto &pc : host.progressCalls) QVERIFY(pc.first < pc.second);
    }

    void textOps()
    {
        const QString sb = root + "/s2";
        const Program p = compile(kScript);
        const RunResult r = Interpreter::run(p, options(sb));
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QFile f(sb + "/app/config.ini");
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString ini = QString::fromUtf8(f.readAll());
        QVERIFY2(ini.contains("[core]\nname=x\nlevel=5\n"), qPrintable(ini));
        QVERIFY(ini.contains("[extra]\nflag=on\n"));
        QFile j(sb + "/app/settings.json");
        QVERIFY(j.open(QIODevice::ReadOnly));
        const auto o = QJsonDocument::fromJson(j.readAll()).object();
        QCOMPARE(o["server"].toObject()["port"].toInt(), 8080);
        QCOMPARE(o["server"].toObject()["hosts"].toArray()[1].toString(), QString("b"));
        QCOMPARE(o["name"].toString(), QString("Test App"));
        QFile h(sb + "/app/hello.txt");
        QVERIFY(h.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(h.readAll()), QString("hello line1\nline2 sum=7 got=1.2.3"));
    }

    void iniEditingPreservesOtherContent()
    {
        const QString sb = root + "/s3";
        QVERIFY(updraft::test::writeFile(sb + "/app/c.ini", "; comment\r\n[a]\r\nk1=1\r\n\r\n[b]\r\nk2=2\r\n"));
        const Program p = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  WriteINIStr "$INSTDIR/c.ini" "a" "k3" "3"
  WriteINIStr "$INSTDIR/c.ini" "A" "k1" "one"
  DeleteINIStr "$INSTDIR/c.ini" "b" "k2"
  ReadINIStr $0 "$INSTDIR/c.ini" "a" "K1"
  StrCpy $1 "$0"
  FileWrite "$INSTDIR/out.txt" "$1"
SectionEnd
)");
        const RunResult r = Interpreter::run(p, options(sb));
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QFile f(sb + "/app/c.ini");
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(f.readAll()), QString("; comment\r\n[a]\r\nk1=one\r\nk3=3\r\n\r\n[b]\r\n"));
        QFile o(sb + "/app/out.txt");
        QVERIFY(o.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(o.readAll()), QString("one"));
    }

    void controlFlowAndCallbacks()
    {
        const QString sb = root + "/s4";
        const Program p = compile(R"(
Product "t"
Name "t"
Version "2.0.0"
InstallDir "/unused"
Var order
Function .onInit
  StrCpy $order "init"
FunctionEnd
Function .onUpgrade
  StrCpy $order "$order,upgrade"
FunctionEnd
Function .onInstSuccess
  FileWrite "$INSTDIR/order.txt" "$order,success mode=$INSTALL_MODE prev=$PREV_VERSION"
FunctionEnd
Function add
  IntOp $0 $0 + $1
FunctionEnd
Section "s"
  StrCpy $0 0
  StrCpy $1 3
  ${ForEach} $2 1 4
    Call add
  ${EndForEach}
  ${If} $0 == 12
    StrCpy $order "$order,sum12"
  ${EndIf}
  StrCmp $0 12 ok bad
  bad:
  Abort "wrong"
  ok:
  ${While} $0 > 10
    IntOp $0 $0 - 1
  ${EndWhile}
  StrCpy $order "$order,w$0"
  ${If} "2.0.0" V> "1.9.9" && $PREV_VERSION V< "$VERSION"
    StrCpy $order "$order,newer"
  ${EndIf}
  ${If} ${Silent}
    StrCpy $order "$order,silent"
  ${EndIf}
  IfFileExists "$INSTDIR/nope" present gone
  gone:
  StrCpy $order "$order,absent"
  present:
SectionEnd
)");
        RunOptions o = options(sb);
        o.mode = updraft::test::u8("upgrade");
        o.prevVersion = updraft::test::u8("1.0.0");
        const RunResult r = Interpreter::run(p, o);
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QFile f(sb + "/app/order.txt");
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(f.readAll()), QString("init,upgrade,sum12,w10,newer,silent,absent,success mode=upgrade prev=1.0.0"));
    }

    void sectionSelection()
    {
        const Program p = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "Core" CORE /required
  CreateDirectory "$INSTDIR/core"
SectionEnd
Section "Default"
  CreateDirectory "$INSTDIR/default"
SectionEnd
Section /o "Extra" EXTRA
  CreateDirectory "$INSTDIR/extra"
SectionEnd
)");
        auto dirs = [&](const QString &sb, const std::function<void(RunOptions &)> &cfg) -> QStringList {
            RunOptions o = options(sb);
            cfg(o);
            const RunResult r = Interpreter::run(p, o);
            if (!r.ok) return QStringList{"ERR " + updraft::test::q(r.error)};
            QStringList l;
            for (const char *d : {"core", "default", "extra"}) if (QDir(sb + "/app/" + d).exists()) l << d;
            return l;
        };
        QCOMPARE(dirs(root + "/sel1", [](RunOptions &) {}), QStringList({"core", "default"}));
        QCOMPARE(dirs(root + "/sel2", [](RunOptions &o) { o.selectionGiven = true; o.selectedSections = {"extra"}; }), QStringList({"core", "extra"}));
        QCOMPARE(dirs(root + "/sel3", [](RunOptions &o) { o.selectionGiven = true; o.selectedSections = {"Default", "EXTRA"}; }), QStringList({"core", "default", "extra"}));
    }

    void messageBoxHeadlessUsesDefaultAndHostCanAnswer()
    {
        const Program p = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  MessageBox MB_YESNO "ok?" /SD IDNO IDYES yes IDNO no
  yes:
  FileWrite "$INSTDIR/r.txt" "yes"
  Goto end
  no:
  FileWrite "$INSTDIR/r.txt" "no"
  end:
SectionEnd
)");
        auto result = [&](const QString &sb, const QString &answer) {
            RecordingHost h;
            h.boxAnswer = answer;
            RunOptions o = options(sb);
            o.host = &h;
            const RunResult r = Interpreter::run(p, o);
            if (!r.ok) return "ERR " + updraft::test::q(r.error);
            QFile f(sb + "/app/r.txt");
            if (!f.open(QIODevice::ReadOnly)) return QString("NOFILE");
            return QString::fromUtf8(f.readAll());
        };
        QCOMPARE(result(root + "/mb1", ""), QString("no"));      // headless: /SD
        QCOMPARE(result(root + "/mb2", "IDYES"), QString("yes")); // interactive host answers
    }

    void abortRollsBackAndRunsFailedCallback()
    {
        const QString sb = root + "/s5";
        const Program p = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Function .onInstFailed
  DetailPrint "FAILED-CALLBACK"
FunctionEnd
Section "s"
  File "README.txt"
  Abort "nope"
SectionEnd
)");
        RecordingHost h;
        RunOptions o = options(sb);
        o.host = &h;
        const RunResult r = Interpreter::run(p, o);
        QVERIFY(!r.ok);
        QVERIFY(r.rolledBack);
        QVERIFY(updraft::test::q(r.error).contains("nope"));
        QCOMPARE(r.errorLine, 11);
        QVERIFY(!QFileInfo::exists(sb + "/app")); // directories created by the run are gone too
        QVERIFY(h.lines.contains("FAILED-CALLBACK"));
        QVERIFY(r.installLog.empty());
    }

    void nofailContinuesAndSetsLastError()
    {
        const QString sb = root + "/s6";
        const Program p = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  Delete "$INSTDIR/sub" /nofail
  CreateDirectory "$INSTDIR/sub"
  Delete "$INSTDIR/sub" /nofail
  FileWrite "$INSTDIR/e.txt" "[$LASTERROR]"
SectionEnd
)");
        const RunResult r = Interpreter::run(p, options(sb));
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY(updraft::test::q(r.warnings[0]).contains("is a directory"));
        QFile f(sb + "/app/e.txt");
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(f.readAll()), QString("[1]"));
    }

    void quitKeepsWhatWasInstalled()
    {
        const QString sb = root + "/s7";
        const Program p = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Function .onInstSuccess
  FileWrite "$INSTDIR/success.txt" "x"
FunctionEnd
Section "s"
  FileWrite "$INSTDIR/a.txt" "x"
  Quit
  FileWrite "$INSTDIR/b.txt" "x"
SectionEnd
)");
        const RunResult r = Interpreter::run(p, options(sb));
        QVERIFY(r.ok && r.quit);
        QVERIFY(QFileInfo::exists(sb + "/app/a.txt"));
        QVERIFY(!QFileInfo::exists(sb + "/app/b.txt"));
        QVERIFY(!QFileInfo::exists(sb + "/app/success.txt"));
    }

    void cancelRollsBack()
    {
        const QString sb = root + "/s8";
        const Program p = compile(kScript);
        RecordingHost h;
        h.cancelAfter = 6;
        RunOptions o = options(sb);
        o.host = &h;
        const RunResult r = Interpreter::run(p, o);
        QVERIFY(!r.ok && r.cancelled && r.rolledBack);
        QVERIFY(!QFileInfo::exists(sb + "/app"));
    }

    void dryRunTouchesNothing()
    {
        const QString sb = root + "/s9";
        const Program p = compile(kScript);
        QVERIFY2(!QFileInfo::exists(sb + "/app"), "exists before the run");
        RecordingHost h;
        RunOptions o = options(sb);
        o.dryRun = true;
        o.host = &h;
        const RunResult r = Interpreter::run(p, o);
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QVERIFY2(!QFileInfo::exists(sb + "/app"), qPrintable(snapshot(sb).keys().join(",") + "\n" + h.lines.join("\n")));
        QVERIFY(r.installLog.empty());
        bool saw = false;
        for (const QString &l : h.lines) saw |= l.startsWith("[dry-run] File");
        QVERIFY(saw);
    }

    void stepLimitStopsInfiniteLoops()
    {
        const Program p = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  loop:
  Goto loop
SectionEnd
)");
        RunOptions o = options(root + "/loop");
        o.maxSteps = 10000;
        const RunResult r = Interpreter::run(p, o);
        QVERIFY(!r.ok);
        QVERIFY(updraft::test::q(r.error).contains("step limit"));
    }

    void rejectsScriptForAnotherOs()
    {
        CompileOptions c;
        c.target = *Target::parse(hostTarget().startsWith("linux") ? "windows-x64" : "linux-x64");
        const auto r = compileSource("t.uds", "Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/x\"\nSection \"s\"\nSectionEnd\n", c);
        RunOptions o = options(root + "/foreign");
        const RunResult run = Interpreter::run(*r.program, o);
        QVERIFY(!run.ok);
        QVERIFY(updraft::test::q(run.error).contains("cannot run on"));
        o.allowForeignTarget = true;
        QVERIFY(Interpreter::run(*r.program, o).ok);
    }

    // ---------- payload safety ----------
    void fileOpRefusesTamperedPayload()
    {
        const QString sb = root + "/s10";
        const Program p = compile("Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/x\"\nSection \"s\"\nFile \"README.txt\"\nSectionEnd\n");
        // the payload file changes after compilation
        const QString copy = root + "/payload2";
        QDir().mkpath(copy);
        QVERIFY(updraft::test::writeFile(copy + "/README.txt", "TAMPERED\n"));
        RunOptions o = options(sb);
        o.payloadDir = updraft::test::u8(copy);
        const RunResult r = Interpreter::run(p, o);
        QVERIFY(!r.ok);
        QVERIFY2(updraft::test::q(r.error).contains("checksum"), qPrintable(updraft::test::q(r.error)));
        QVERIFY(!QFileInfo::exists(sb + "/app/README.txt"));
    }

    void fileOpRefusesSourceOutsidePayload()
    {
        Program p = compile("Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/x\"\nSection \"s\"\nFile \"README.txt\"\nSectionEnd\n");
        auto entries = updraft::QtJson::toQt(p.sections[0].code[0].data).toArray();
        auto e = entries[0].toObject();
        e["src"] = "../outside.txt";
        entries[0] = e;
        p.sections[0].code[0].data = updraft::QtJson::fromQt(entries);
        const RunResult r = Interpreter::run(p, options(root + "/s11"));
        QVERIFY(!r.ok);
        QVERIFY(updraft::test::q(r.error).contains("not a relative payload path"));
#ifndef Q_OS_WIN
        // a symlink inside the payload pointing outside is refused as well
        const QString evil = root + "/payload3";
        QDir().mkpath(evil);
        QVERIFY(updraft::test::writeFile(root + "/secret.txt", "secret"));
        QVERIFY(QFile::link(root + "/secret.txt", evil + "/README.txt"));
        RunOptions o = options(root + "/s12");
        o.payloadDir = updraft::test::u8(evil);
        const Program q = compile("Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/x\"\nSection \"s\"\nFile \"README.txt\"\nSectionEnd\n");
        const RunResult r2 = Interpreter::run(q, o);
        QVERIFY(!r2.ok);
        QVERIFY(!QFileInfo::exists(root + "/s12/app/README.txt"));
#endif
    }

    // ---------- process ops ----------
    void execOps()
    {
        const QString sb = root + "/s13";
        const QString cm = QStringLiteral(CMAKE_COMMAND_PATH);
        const Program p = compile(QString(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  ExecCapture '"%1" -E echo hello world' $0
  ExecWait '"%1" -E true' $1
  ExecWait '"%1" -E false' $2
  ExecWait '"%1" -E false' /nofail
  FileWrite "$INSTDIR/x.txt" "$0|$1|$2"
  ExecWait '"%1" -E false'
SectionEnd
)").arg(cm));
        const RunResult r = Interpreter::run(p, options(sb));
        QVERIFY(!r.ok);                                   // last ExecWait has no result var and fails
        QVERIFY2(updraft::test::q(r.error).contains("exited with code"), qPrintable(updraft::test::q(r.error)));
        QVERIFY(r.rollback.irreversible.size() >= 1);     // Exec ops are reported, not pretended-undone
        QVERIFY(!QFileInfo::exists(sb + "/app/x.txt"));   // but the file write was undone
    }

    // ---------- environment backends ----------
    void envBackendsUser()
    {
#ifdef Q_OS_WIN
        QSKIP("POSIX env backends");
#endif
        const QString sb = root + "/s14";
        const Program p = compile(R"(
Product "acme"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  EnvSet user ACME_HOME "$INSTDIR"
  EnvPathAppend user "$INSTDIR/bin"
  EnvPathPrepend user "$INSTDIR/first"
  EnvPathAppend user "$INSTDIR/bin"
SectionEnd
)");
        const RunResult r = Interpreter::run(p, options(sb));
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        const QString f = sb + "/home/.config/updraft/profile.d/acme.sh";
        QFile fh(f);
        QVERIFY(fh.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(fh.readAll());
        QVERIFY2(text.contains("export ACME_HOME='" + sb + "/app'"), qPrintable(text));
        QCOMPARE(text.count(sb + "/app/bin'"), 1);   // generated once, no duplicates
        QCOMPARE(text.count(sb + "/app/bin\""), 1);  // and once in the model line
        QVERIFY(text.contains("PATH=\"$PATH:$__updraft_d\""));
        // the generated file is valid shell and produces the right PATH
#ifndef Q_OS_WIN
        QProcess sh;
        sh.start("/bin/sh", {"-c", ". '" + f + "'; echo \"$ACME_HOME|$PATH\""});
        QVERIFY(sh.waitForFinished(5000));
        const QString out = QString::fromUtf8(sh.readAllStandardOutput()).trimmed();
        QVERIFY2(out.startsWith(sb + "/app|" + sb + "/app/first:"), qPrintable(out));
        QVERIFY(out.endsWith(":" + sb + "/app/bin"));
#endif
    }

    void envBackendsSystem()
    {
#ifdef Q_OS_WIN
        QSKIP("POSIX env backends");
#endif
        const QString sb = root + "/s15";
        const Program p = compile(R"(
Product "acme"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  EnvPathAppend system "$INSTDIR/bin"
  ${If} ${IsLinux}
    EnvSet system FOO "bar baz"
  ${EndIf}
SectionEnd
)");
        const RunResult r = Interpreter::run(p, options(sb));
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        if (hostTarget().startsWith("macos")) {
            QFile f(sb + "/sys/etc/paths.d/updraft-acme");
            QVERIFY(f.open(QIODevice::ReadOnly));
            QCOMPARE(QString::fromUtf8(f.readAll()), sb + "/app/bin\n");
        } else {
            QVERIFY(QFileInfo::exists(sb + "/sys/etc/profile.d/updraft-acme.sh"));
        }
        // macOS: system EnvSet is unsupported and fails cleanly
        const Program q = compile("Product \"acme\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/x\"\nSection \"s\"\nEnvSet system FOO bar\nEnvSet bogus FOO bar\nSectionEnd\n");
        const RunResult r2 = Interpreter::run(q, options(root + "/s15b"));
        if (hostTarget().startsWith("macos")) QVERIFY(updraft::test::q(r2.error).contains("not supported on macOS"));
        QVERIFY(!r2.ok);
    }

    // ---------- rollback identity: every op, every failure point ----------
    void failAtEveryOpRestoresTheSandbox()
    {
        const Program p = compile(kScript);
        const QString base = root + "/rb";
        auto seed = [&](const QString &sb) {
            QDir(sb).removeRecursively();
            // pre-existing content that the script overwrites, edits, deletes or renames
            QVERIFY(updraft::test::writeFile(sb + "/app/bin/app", "OLD-APP\n", QFileDevice::ReadOwner | QFileDevice::WriteOwner));
            QVERIFY(updraft::test::writeFile(sb + "/app/config.ini", "[core]\nname=old\n[keep]\nx=1\n"));
            QVERIFY(updraft::test::writeFile(sb + "/app/settings.json", "{\"name\":\"old\",\"keep\":[1,2]}"));
            QVERIFY(updraft::test::writeFile(sb + "/app/old.cfg", "legacy"));
            QVERIFY(updraft::test::writeFile(sb + "/app/user.txt", "mine"));
            QVERIFY(updraft::test::writeFile(sb + "/home/.config/updraft/profile.d/acme.sh", "# pre-existing\n"));
            QDir().mkpath(sb + "/app/olddir/deep");
            QVERIFY(updraft::test::writeFile(sb + "/app/olddir/deep/f.txt", "f"));
        };
        // clean run to learn the op count
        const QString ref = base + "/ref";
        seed(ref);
        RunOptions o0 = options(ref);
        const RunResult clean = Interpreter::run(p, o0);
        QVERIFY2(clean.ok, qPrintable(updraft::test::q(clean.error)));
        const int ops = clean.opsExecuted;
        QVERIFY(ops > 15);

        int checked = 0;
        for (int k = 0; k < ops; ++k) {
            const QString sb = base + QString("/k%1").arg(k);
            seed(sb);
            const auto before = snapshot(sb);
            RunOptions o = options(sb);
            o.fault.failAtOp = k;
            const RunResult r = Interpreter::run(p, o);
            QVERIFY2(!r.ok, qPrintable(QString("failAtOp %1 did not fail").arg(k)));
            QVERIFY2(r.rolledBack, qPrintable(QString("op %1: %2").arg(k).arg(QtText::fromStd(r.rollback.warnings).join("; "))));
            QVERIFY2(r.rollback.warnings.empty(), qPrintable(QtText::fromStd(r.rollback.warnings).join("; ")));
            const auto after = snapshot(sb);
            if (before != after) {
                QStringList diff;
                for (auto it = before.begin(); it != before.end(); ++it) if (after.value(it.key()) != it.value()) diff << "changed/missing: " + it.key();
                for (auto it = after.begin(); it != after.end(); ++it) if (!before.contains(it.key())) diff << "extra: " + it.key();
                QFAIL(qPrintable(QString("sandbox differs after failure at op %1:\n%2").arg(k).arg(diff.join('\n'))));
            }
            QVERIFY(r.installLog.empty());
            ++checked;
            QDir(sb).removeRecursively();
        }
        QCOMPARE(checked, ops);
    }

    // ---------- crash recovery ----------
    // Crash at every op (before and after its effect) and at every journal row, then "restart": a brand new
    // StateDb connection on the same file plus the agent's backup directory is all recovery gets.
    void crashThenRecoverFromTheDatabase()
    {
        const Program p = compile(kScript);
        const QString base = root + "/cr";
        auto seed = [&](const QString &sb) {
            QDir(sb).removeRecursively();
            QVERIFY(updraft::test::writeFile(sb + "/app/bin/app", "OLD-APP\n", QFileDevice::ReadOwner | QFileDevice::WriteOwner));
            QVERIFY(updraft::test::writeFile(sb + "/app/config.ini", "[core]\nname=old\n"));
            QVERIFY(updraft::test::writeFile(sb + "/app/old.cfg", "legacy"));
            QVERIFY(updraft::test::writeFile(sb + "/app/user.txt", "mine"));
            QDir().mkpath(sb + "/app/olddir/deep");
            QVERIFY(updraft::test::writeFile(sb + "/app/olddir/deep/f.txt", "f"));
            QDir().mkpath(sb + "/home");
        };
        const QString ref = base + "/ref";
        seed(ref);
        const RunResult clean = Interpreter::run(p, options(ref));
        QVERIFY(clean.ok);
        QVERIFY(clean.journalRows > clean.opsExecuted / 2);

        enum Mode { AfterOp, BeforeOp, AtRow };
        int sweeps = 0;
        for (const Mode mode : {AfterOp, BeforeOp, AtRow}) {
            const int n = mode == AtRow ? clean.journalRows : clean.opsExecuted;
            for (int k = 0; k < n; ++k) {
                const QString sb = base + QString("/%1_%2").arg(int(mode)).arg(k);
                seed(sb);
                const auto before = snapshot(sb);
                const QString dbPath = sb + "-state.db";
                const QString stateDir = sb + "-state";
                int job = 0;
                {
                    StateDb db;
                    QVERIFY(db.open(dbPath.toStdString()));
                    job = db.createJob("t", "install", "", "1.0.0");
                    QVERIFY(job > 0);
                    StateJournalSink sink(&db, job);
                    RunOptions o = options(sb);
                    o.journalSink = &sink;
                    o.backupDir = updraft::test::u8(QtText::fromStd(Journal::backupDirFor(stateDir.toStdString(), job)));
                    o.autoRollback = false;
                    if (mode == AtRow) o.fault.crashAtRow = k;
                    else { o.fault.crashAtOp = k; o.fault.crashBeforeExecute = mode == BeforeOp; }
                    const RunResult r = Interpreter::run(p, o);
                    QVERIFY2(r.crashed, qPrintable(QString("mode %1 point %2 did not crash: %3").arg(int(mode)).arg(k).arg(r.error)));
                    db.close();                       // the process "dies": nothing but files remain
                }
                StateDb db2;                          // restart
                QVERIFY(db2.open(dbPath.toStdString()));
                const RollbackReport rep = recoverJob(&db2, job, Journal::backupDirFor(stateDir.toStdString(), job));
                QVERIFY2(rep.ok, qPrintable(updraft::test::q(rep.warnings).join("; ")));
                QVERIFY(recoverJob(&db2, job, Journal::backupDirFor(stateDir.toStdString(), job)).ok);   // idempotent

                const auto after = snapshot(sb);
                if (before != after) {
                    QStringList diff;
                    for (auto it = before.begin(); it != before.end(); ++it) if (after.value(it.key()) != it.value()) diff << "changed/missing: " + it.key();
                    for (auto it = after.begin(); it != after.end(); ++it) if (!before.contains(it.key())) diff << "extra: " + it.key();
                    QFAIL(qPrintable(QString("not restored after crash (mode %1, point %2):\n%3").arg(int(mode)).arg(k).arg(diff.join('\n'))));
                }
                db2.close();
                QDir(sb).removeRecursively();
                QDir(stateDir).removeRecursively();
                QFile::remove(dbPath);
                ++sweeps;
            }
        }
        QCOMPARE(sweeps, 2 * clean.opsExecuted + clean.journalRows);
    }

    void lostBackupIsReportedNotHidden()
    {
        const QString sb = root + "/lost";
        QVERIFY(updraft::test::writeFile(sb + "/app/data.txt", "ORIGINAL"));
        const Program p = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  FileWrite "$INSTDIR/data.txt" "NEW"
  Abort "stop"
SectionEnd
)");
        StateDb db;
        QVERIFY(db.open((sb + "-state.db").toStdString()));
        const int job = db.createJob("t", "install", "", "1.0.0");
        StateJournalSink sink(&db, job);
        RunOptions o = options(sb);
        o.journalSink = &sink;
        o.backupDir = updraft::test::u8(QtText::fromStd(Journal::backupDirFor((sb + "-state").toStdString(), job)));
        o.autoRollback = false;
        QVERIFY(!Interpreter::run(p, o).ok);
        QDir(updraft::test::q(o.backupDir)).removeRecursively();          // e.g. the disk lost them
        const RollbackReport rep = recoverJob(&db, job, o.backupDir);
        QVERIFY(!rep.ok);
        QVERIFY2(updraft::test::q(rep.warnings).join(" ").contains("missing"), qPrintable(updraft::test::q(rep.warnings).join("; ")));
    }

    void persistentJournalRequiresADurableBackupDir()
    {
        const Program p = compile("Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/x\"\nSection \"s\"\nSectionEnd\n");
        StateDb db;
        QVERIFY(db.open((root + "/dur-state.db").toStdString()));
        StateJournalSink sink(&db, db.createJob("t", "install", "", "1.0.0"));
        RunOptions o = options(root + "/dur");
        o.journalSink = &sink;
        o.backupDir.clear();
        const RunResult r = Interpreter::run(p, o);
        QVERIFY(!r.ok);
        QVERIFY(updraft::test::q(r.error).contains("backupDir"));
    }

    void fileNamesContainingDoubleDotsAreFine()
    {
        const QString pl = root + "/payload-dots";
        QVERIFY(updraft::test::writeFile(pl + "/v1..2.txt", "dots"));
        CompileOptions c;
        c.target = *Target::parse(updraft::test::u8(hostTarget()));
        c.payloadDir = updraft::test::u8(pl);
        const auto cr = compileSource("t.uds", "Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/x\"\nSection \"s\"\nFile \"v1..2.txt\"\nSectionEnd\n", c);
        QVERIFY(cr.ok());
        RunOptions o = options(root + "/dots");
        o.payloadDir = updraft::test::u8(pl);
        const RunResult r = Interpreter::run(*cr.program, o);
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QVERIFY(QFileInfo::exists(root + "/dots/app/v1..2.txt"));
    }

    void bigFolderInOneStepReportsBytes()
    {
        // `File /r` of a folder is one op: without byte progress the bar would freeze for the whole copy
        const QString pl = root + "/payload-big";
        QByteArray mib(1 << 20, 'x');
        QVERIFY(updraft::test::writeFile(pl + "/data/a.bin", mib.repeated(6)));
        QVERIFY(updraft::test::writeFile(pl + "/data/b.bin", mib.repeated(2)));
        CompileOptions c;
        c.target = *Target::parse(updraft::test::u8(hostTarget()));
        c.payloadDir = updraft::test::u8(pl);
        const auto cr = compileSource("t.uds", "Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/x\"\nSection \"s\"\nSetOutPath \"$INSTDIR\"\nFile /r \"data\"\nSectionEnd\n", c);
        QVERIFY(cr.ok());
        RunOptions o = options(root + "/big");
        o.payloadDir = updraft::test::u8(pl);
        RecordingHost h;
        o.host = &h;
        const RunResult r = Interpreter::run(*cr.program, o);
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QVERIFY(!h.steps.isEmpty());
        const qint64 total = 8 << 20;
        for (int i = 0; i < h.steps.size(); ++i) {
            QCOMPARE(h.steps[i].total, total);
            if (i) QVERIFY(h.steps[i].done >= h.steps[i - 1].done);
        }
        QCOMPARE(h.steps.last().done, total);                    // always ends at 100%
        QVERIFY(!h.steps.last().item.isEmpty());
    }

    // ---------- uninstall ----------
    void uninstallRestoresTheSandboxAndKeepsUserFiles()
    {
        const QString sb = root + "/un1";
        QDir().mkpath(sb + "/home");
        const Program p = compile(kScript);
        const auto pristine = snapshot(sb);
        const RunResult inst = Interpreter::run(p, options(sb));
        QVERIFY2(inst.ok, qPrintable(updraft::test::q(inst.error)));
        QVERIFY(snapshot(sb) != pristine);

        // a file the user added to a directory we created must survive
        QVERIFY(updraft::test::writeFile(sb + "/app/bin/lib/user-notes.txt", "keep me"));

        const RunResult un = Interpreter::uninstall(p, inst.installLog, options(sb));
        QVERIFY2(un.installLog.empty(), "an uninstall result must not carry an install log");
        QVERIFY2(un.ok, qPrintable(updraft::test::q(un.error)));
        QVERIFY(QFileInfo::exists(sb + "/app/bin/lib/user-notes.txt"));
        QVERIFY(!QFileInfo::exists(sb + "/app/bin/app"));
        QVERIFY(!QFileInfo::exists(sb + "/app/settings.json"));
        QVERIFY(!QFileInfo::exists(sb + "/home/.config/updraft/profile.d/acme.sh"));
        bool warned = false;
        for (const QString &w : updraft::test::q(un.warnings)) warned |= w.contains("left") && w.contains("lib");
        QVERIFY2(warned, qPrintable(updraft::test::q(un.warnings).join("\n")));

        // without the stray file everything is gone again
        QFile::remove(sb + "/app/bin/lib/user-notes.txt");
        const RunResult un2 = Interpreter::uninstall(p, inst.installLog, options(sb));
        QVERIFY2(un2.ok, qPrintable(updraft::test::q(un2.error)));
        QCOMPARE(snapshot(sb), pristine);
    }

    void uninstallRunsCallbacksAndUnwindsOnFailure()
    {
        const QString sb = root + "/un2";
        const Program p = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Function un.onUninstall
  FileWrite "$INSTDIR/marker.txt" "m"
  Abort "refuse"
FunctionEnd
Section "s"
  FileWrite "$INSTDIR/a.txt" "a"
SectionEnd
)");
        const RunResult inst = Interpreter::run(p, options(sb));
        QVERIFY(inst.ok);
        const auto before = snapshot(sb);
        const RunResult un = Interpreter::uninstall(p, inst.installLog, options(sb));
        QVERIFY(!un.ok);
        QVERIFY(un.rolledBack);
        QCOMPARE(snapshot(sb), before);   // the script's own marker file was rolled back as well
    }

    void uninstallFailureAtEveryStepRestoresState()
    {
        const QString base = root + "/un3";
        const Program p = compile(kScript);
        const QString ref = base + "/ref";
        QDir().mkpath(ref + "/home");
        const RunResult inst = Interpreter::run(p, options(ref));
        QVERIFY(inst.ok);
        const int n = int(inst.installLog.size());
        QVERIFY(n > 5);
        for (int k = 0; k < n; ++k) {
            const QString sb = base + QString("/k%1").arg(k);
            QDir().mkpath(sb + "/home");
            const RunResult i2 = Interpreter::run(p, options(sb));
            QVERIFY(i2.ok);
            const auto before = snapshot(sb);
            RunOptions o = options(sb);
            o.fault.failAtOp = k;
            const RunResult un = Interpreter::uninstall(p, i2.installLog, o);
            QVERIFY2(!un.ok, qPrintable(QString("k=%1").arg(k)));
            QCOMPARE(snapshot(sb), before);
            QDir(sb).removeRecursively();
        }
    }

    // ---------- individual op behaviours ----------
    void chmodSymlinkRenameCopyDelete()
    {
#ifdef Q_OS_WIN
        QSKIP("POSIX ops");
#endif
        const QString sb = root + "/ops1";
        const Program p = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  FileWrite "$INSTDIR/a.txt" "alpha"
  Chmod "$INSTDIR/a.txt" 0600
  Rename "$INSTDIR/a.txt" "$INSTDIR/sub/b.txt"
  CopyFiles "$INSTDIR/sub/b.txt" "$INSTDIR/copy.txt"
  CreateDirectory "$INSTDIR/tree/x"
  FileWrite "$INSTDIR/tree/x/f.txt" "f"
  CopyFiles /r "$INSTDIR/tree" "$INSTDIR/tree2"
  Symlink "sub/b.txt" "$INSTDIR/link"
  Delete "$INSTDIR/copy.txt"
  RMDir /r "$INSTDIR/tree"
SectionEnd
)");
        const RunResult r = Interpreter::run(p, options(sb));
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QVERIFY(!QFileInfo::exists(sb + "/app/a.txt"));
        QCOMPARE(int(QFileInfo(sb + "/app/sub/b.txt").permissions() & 0x7077), int(QFileDevice::ReadOwner | QFileDevice::WriteOwner));
        QVERIFY(!QFileInfo::exists(sb + "/app/copy.txt"));
        QVERIFY(!QFileInfo::exists(sb + "/app/tree"));
        QVERIFY(QFileInfo::exists(sb + "/app/tree2/x/f.txt"));
        QVERIFY(QFileInfo(sb + "/app/link").isSymLink());
        QCOMPARE(QFile::symLinkTarget(sb + "/app/link"), sb + "/app/sub/b.txt");
        // the install log forgot things that no longer exist
        for (const auto &e : r.installLog) QVERIFY2(updraft::uds::Files::existsAny(e.target), (e.kind + " " + e.target).c_str());
    }

    void dangerousRmdirRefused()
    {
        const QString sb = root + "/ops2";
        const Program p = compile("Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/unused\"\nSection \"s\"\nRMDir /r \"/\"\nSectionEnd\n");
        const RunResult r = Interpreter::run(p, options(sb));
        QVERIFY(!r.ok);
        QVERIFY(updraft::test::q(r.error).contains("refusing"));
    }

    void fileReplaceAndJsonErrors()
    {
        const QString sb = root + "/ops3";
        QVERIFY(updraft::test::writeFile(sb + "/app/t.txt", "a-b-a"));
        QVERIFY(updraft::test::writeFile(sb + "/app/bad.json", "{oops"));
        const Program p = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  FileReplace "$INSTDIR/t.txt" "a" "XY"
  JsonGet $0 "$INSTDIR/bad.json" "x"
  FileWrite "$INSTDIR/lasterr.txt" "$LASTERROR"
  JsonSet "$INSTDIR/bad.json" "x" "1"
SectionEnd
)");
        const RunResult r = Interpreter::run(p, options(sb));
        QVERIFY(!r.ok);
        QVERIFY(updraft::test::q(r.error).contains("not valid JSON"));
        QFile f(sb + "/app/t.txt");
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(f.readAll()), QString("a-b-a")); // rolled back
    }
};

const char *TstUdsRun::kScript = R"(
Product "acme"
Name "Test App"
Version "1.2.3"
InstallDir "/unused"
Var tmp

Function .onInit
  DetailPrint "init"
FunctionEnd

Section "Core" CORE /required
  SetOutPath "$INSTDIR"
  File /r "bin"
  File "README.txt"
  File "config.ini"
  File /r "empty"
  WriteINIStr "$INSTDIR/config.ini" "core" "level" "5"
  WriteINIStr "$INSTDIR/config.ini" "extra" "flag" "on"
  JsonSet "$INSTDIR/settings.json" "name" "$NAME"
  JsonSet "$INSTDIR/settings.json" "server.port" "json:8080"
  JsonSet "$INSTDIR/settings.json" "server.hosts[0]" "a"
  JsonSet "$INSTDIR/settings.json" "server.hosts[1]" "b"
  IntOp $0 3 + 4
  JsonGet $1 "$INSTDIR/settings.json" "name"
  ReadINIStr $2 "$INSTDIR/config.ini" "core" "name"
  StrCpy $tmp "$VERSION"
  FileWrite "$INSTDIR/hello.txt" "hello line1$\nline2 sum=$0 got=$tmp"
  ${If} ${FileExists} "$INSTDIR/old.cfg"
    Rename "$INSTDIR/old.cfg" "$INSTDIR/old.cfg.bak"
  ${EndIf}
  ${If} ${DirExists} "$INSTDIR/olddir"
    RMDir /r "$INSTDIR/olddir"
  ${EndIf}
  Delete "$INSTDIR/user.txt"
  ${If} ${IsMacOS}
    Chmod "$INSTDIR/bin/app" 0755
  ${EndIf}
  ${If} ${IsWindows}
    DetailPrint "no POSIX env snippets on Windows"
  ${Else}
    EnvSet user ACME_HOME "$INSTDIR"
    EnvPathAppend user "$INSTDIR/bin"
  ${EndIf}
  CreateDirectory "$INSTDIR/logs/archive"
  ${If} ${IsMacOS}
    Symlink "$INSTDIR/bin/app" "$HOME/.local/bin/acme"
  ${EndIf}
  ${If} ${IsLinux}
    Symlink "$INSTDIR/bin/app" "$HOME/.local/bin/acme"
  ${EndIf}
SectionEnd

Section /o "Extras" EXTRAS
  CopyFiles "$INSTDIR/README.txt" "$INSTDIR/docs/README.copy"
SectionEnd
)";

QTEST_GUILESS_MAIN(TstUdsRun)
#include "tst_uds_run.moc"
