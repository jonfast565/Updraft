// Self-update hand-off (updraft-swap): healthy, unhealthy and failed updates, and a crash at every phase. After any of
// them, resuming must leave the machine wholly on the old version or wholly on the new one - never a mix.
#include "../support/TestUtil.h"
#include "updraft/core/QtText.h"
#include "updraft/package/Package.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/swap/Swap.h"
#include "updraft/uds/Compiler.h"

#include "updraft/core/QtJson.h"

#include <QDirIterator>
#include <QJsonArray>
#include <QRandomGenerator>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QCryptographicHash>
#include <QTest>

using namespace updraft;
using namespace updraft::swap;
using updraft::test::readAll;
using updraft::test::writeFile;

namespace {
QString hostTarget()
{
#if defined(Q_OS_MACOS)
    return QSysInfo::currentCpuArchitecture() == u"arm64" ? QStringLiteral("macos-arm64") : QStringLiteral("macos-x64");
#elif defined(Q_OS_WIN)
    return QStringLiteral("windows-x64");
#else
    return QStringLiteral("linux-x64");
#endif
}

// Every file below a world's sys dir; contents with the world's own path made neutral (install records hold paths).
QMap<QString, QByteArray> snapshot(const QString &dir)
{
    const QByteArray world = QFileInfo(dir).absolutePath().toUtf8();
    QMap<QString, QByteArray> m;
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString p = it.next();
        m.insert(p.mid(dir.size()), readAll(p).replace(world, "<WORLD>"));
    }
    return m;
}
} // namespace


// The install-log JSON as the Qt code wrote and read it (core/JournalTypes.h before the std port).
namespace reference {
struct Entry { QString kind, target, meta, section; };
QJsonObject toJson(const Entry &e)
{
    QJsonObject o{{"kind", e.kind}, {"target", e.target}, {"meta", e.meta}};
    if (!e.section.isEmpty()) o.insert(QStringLiteral("section"), e.section);
    return o;
}
Entry fromJson(const QJsonObject &o)
{
    return {o.value(QStringLiteral("kind")).toString(), o.value(QStringLiteral("target")).toString(), o.value(QStringLiteral("meta")).toString(),
            o.value(QStringLiteral("section")).toString()};
}
} // namespace reference

class TstSwap : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    QString root, v1, v2, broken;

    QString build(const QString &version, const QMap<QString, QByteArray> &files, const QString &extra, const QString &tag = {})
    {
        const QString payload = root + "/payload-" + version + tag;
        for (auto it = files.cbegin(); it != files.cend(); ++it) if (!writeFile(payload + "/bin/" + it.key(), it.value())) return {};
        const QString src = QStringLiteral(R"(Product "agent"
Name "Agent"
Version "%1"
InstallDir "$HOME/agent"
Section "Core" CORE /required
  SetOutPath "$INSTDIR"
  File /r "bin"
  FileWrite "$INSTDIR/version.txt" "%1"
  EnvSet user AGENT_VERSION "%1"
%2
SectionEnd
)").arg(version, extra);
        uds::CompileOptions co;
        co.target = *uds::Target::parse(hostTarget().toStdString());
        co.payloadDir = payload.toStdString();
        const auto r = uds::compileSource("agent.uds", src.toStdString(), co);
        if (!r.ok()) { qWarning() << (r.diagnostics.empty() ? QString() : QString::fromStdString(r.diagnostics.front().toString())); return {}; }
        const QString out = root + "/agent-" + version + tag + ".upkg";
        if (!pkg::Package::build(out.toStdString(), {1, "agent", version.toStdString(), QString(hostTarget()).toStdString()},
                                 r.program->dump(), {}, QString(payload).toStdString()))
            return {};
        return out;
    }

    struct World { QString sys, inst, swap; uds::SystemContext ctx; };

    // A machine with v1 installed (committed), and a swap directory planned for `pkg`.
    World world(const QString &name, const QString &pkg, bool healthy)
    {
        World w;
        w.sys = root + "/" + name + "/sys";
        w.ctx = uds::SystemContext::sandbox(w.sys.toStdString());
        w.inst = QString::fromStdString(w.ctx.home) + "/agent";
        w.swap = root + "/" + name + "/state/swap";
        setup::SetupOptions so;
        so.package = updraft::test::u8(v1);
        so.instDir = updraft::test::u8(w.inst);
        so.silent = true;
        so.systemOverride = w.ctx;
        setup::SetupSession s(so);
        std::string err;
        if (!s.load(&err) || !s.install(nullptr).ok) qFatal("cannot install v1: %s", err.c_str());
        QDir().mkpath(w.swap);
        SwapPlan p;
        p.product = "agent";
        p.package = updraft::test::u8(pkg);
        p.instDir = updraft::test::u8(w.inst);
        p.from = "1.0.0";
        p.to = "2.0.0";
        p.mode = "upgrade";
        p.system = w.ctx;
        p.confirmTimeoutMs = 1500;
        p.waitExitMs = 2000;
        p.restartCommand = healthy ? std::vector<std::string>{CMAKE_COMMAND_PATH, "-E", "touch", SwapDir(updraft::test::u8(w.swap)).confirmed()} : std::vector<std::string>{CMAKE_COMMAND_PATH, "-E", "true"};
        p.stopCommand = {CMAKE_COMMAND_PATH, "-E", "true"};
        if (std::string planErr; !SwapDir(updraft::test::u8(w.swap)).writePlan(p, &planErr)) qFatal("plan: %s", planErr.c_str());
        return w;
    }

    QMap<QString, QByteArray> m_old, m_new;   // relative trees of a clean v1 / v2 machine

    void checkClean(const World &w)
    {
        QVERIFY2(!QFileInfo::exists(updraft::test::q(SwapDir(updraft::test::u8(w.swap)).backup())) || QDir(updraft::test::q(SwapDir(updraft::test::u8(w.swap)).backup())).isEmpty(), "backups left behind");
        QVERIFY2(FileJournalSink(SwapDir(updraft::test::u8(w.swap)).journal()).load().empty(), "journal left behind");
    }

private slots:
    void systemContextRoundTripsEveryField()
    {
        uds::SystemContext c;
        int n = 0;
        for (const auto &f : uds::SystemContext::fields()) c.*f.member = "/f" + std::to_string(++n) + "/\u00e9";
        QCOMPARE(n, 13);   // fields() lists every member (SystemContext.cpp asserts it)
        QVERIFY(SwapPlan::systemFromJson(SwapPlan::systemToJson(c)) == c);
    }

    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        root = QFileInfo(m_dir.path()).canonicalFilePath();
        v1 = build("1.0.0", {{"app.txt", "one"}, {"old-only.txt", "gone in 2"}, {"lib/core.bin", QByteArray(3000, 'a')}}, {});
        v2 = build("2.0.0", {{"app.txt", "two"}, {"new-only.txt", "new in 2"}, {"lib/core.bin", QByteArray(4000, 'b')}}, {});
        broken = build("2.0.0", {{"app.txt", "two"}}, "  Abort \"broken build\"", "-broken");
        QVERIFY(!v1.isEmpty() && !v2.isEmpty() && !broken.isEmpty());
        // reference trees
        const World a = world("ref-old", v1, true);
        m_old = snapshot(a.sys);
        setup::SetupOptions so;
        so.package = updraft::test::u8(v2);
        so.instDir = updraft::test::u8(a.inst);
        so.silent = true;
        so.systemOverride = a.ctx;
        setup::SetupSession s(so);
        s.setMode("upgrade", "1.0.0");
        std::string err;
        QVERIFY(s.load(&err));
        const auto r2 = s.install(nullptr);
        QVERIFY2(r2.ok, qPrintable(updraft::test::q(r2.error)));
        m_new = snapshot(a.sys);
        QVERIFY(m_old != m_new);
        QVERIFY(m_new.value("/home/agent/bin/app.txt") == "two");
    }

    void healthyUpdateIsCommitted()
    {
        const World w = world("healthy", v2, true);
        const SwapState s = SwapRunner(updraft::test::u8(w.swap)).run();
        QCOMPARE(Phases::name(s.phase), std::string("committed"));
        QCOMPARE(snapshot(w.sys), m_new);
        QVERIFY(!s.installLog.empty());
        QCOMPARE(SwapDir(updraft::test::u8(w.swap)).readState()->phase, Phase::Committed);
        checkClean(w);
    }

    void unconfirmedUpdateIsRolledBack()
    {
        const World w = world("unhealthy", v2, false);
        const SwapState s = SwapRunner(updraft::test::u8(w.swap)).run();
        QCOMPARE(Phases::name(s.phase), std::string("rolledBack"));
        QVERIFY2(updraft::test::q(s.error).contains("did not confirm"), qPrintable(updraft::test::q(s.error)));
        QCOMPARE(snapshot(w.sys), m_old);
        QVERIFY(s.installLog.empty());
        checkClean(w);
    }

    void failingInstallIsRolledBack()
    {
        const World w = world("broken", broken, true);
        const SwapState s = SwapRunner(updraft::test::u8(w.swap)).run();
        QCOMPARE(Phases::name(s.phase), std::string("rolledBack"));
        QVERIFY2(updraft::test::q(s.error).contains("broken build"), qPrintable(updraft::test::q(s.error)));
        QCOMPARE(snapshot(w.sys), m_old);
        checkClean(w);
    }

    // ---------- security ----------
    void packageReplacedAfterPlanningIsRefused()
    {
        const QString pkg = root + "/swapped.upkg";
        QFile::remove(pkg);
        QVERIFY(QFile::copy(v2, pkg));
        const World w = world("swapped", pkg, true);
        SwapPlan p = *SwapDir(updraft::test::u8(w.swap)).readPlan(nullptr);
        QFile f(v2);
        QVERIFY(f.open(QIODevice::ReadOnly));
        p.sha256 = QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex().toStdString();   // what the manifest signed
        QVERIFY(SwapDir(updraft::test::u8(w.swap)).writePlan(p, nullptr));
        QFile::remove(pkg);
        QVERIFY(QFile::copy(broken, pkg));                                    // replaced after the agent checked it
        const SwapState s = SwapRunner(updraft::test::u8(w.swap)).run();
        QCOMPARE(Phases::name(s.phase), std::string("rolledBack"));
        QVERIFY2(updraft::test::q(s.error).contains("SHA-256"), qPrintable(updraft::test::q(s.error)));
        QCOMPARE(snapshot(w.sys), m_old);
    }

#ifndef Q_OS_WIN
    void untrustedSwapDirectoryIsNotFollowed()
    {
        const World w = world("open", v2, true);
        QFile::setPermissions(w.swap, QFile::Permissions(0x7777));            // anyone could have written the plan
        const SwapState s = SwapRunner(updraft::test::u8(w.swap)).run();
        QCOMPARE(Phases::name(s.phase), std::string("failed"));
        QVERIFY2(updraft::test::q(s.error).contains("untrusted"), qPrintable(updraft::test::q(s.error)));
        QCOMPARE(snapshot(w.sys), m_old);
        QVERIFY2(!QFileInfo::exists(updraft::test::q(SwapDir(updraft::test::u8(w.swap)).state())), "nothing may be written into an untrusted directory");
        QVERIFY(!QFileInfo::exists(updraft::test::q(SwapDir(updraft::test::u8(w.swap)).confirmed())));          // and no command from the plan was run
    }
#endif

    void agentThatDoesNotExitChangesNothing()
    {
        const World w = world("stuck", v2, true);
        QProcess sleeper;
        sleeper.start(CMAKE_COMMAND_PATH, {"-E", "sleep", "10"});
        QVERIFY(sleeper.waitForStarted());
        SwapPlan p = *SwapDir(updraft::test::u8(w.swap)).readPlan(nullptr);
        p.agentPid = std::int64_t(sleeper.processId());
        p.waitExitMs = 300;
        QVERIFY(SwapDir(updraft::test::u8(w.swap)).writePlan(p, nullptr));
        const SwapState s = SwapRunner(updraft::test::u8(w.swap)).run();
        sleeper.kill();
        sleeper.waitForFinished();
        QCOMPARE(Phases::name(s.phase), std::string("failed"));
        QCOMPARE(snapshot(w.sys), m_old);
    }

    void crashAtEveryPhaseResumesToOldOrNew()
    {
        struct Case { QString name; bool healthy; std::optional<Phase> die; int crashAtOp; bool expectNew; };
        QList<Case> cases = {
            {"die-waiting", true, Phase::Waiting, -1, true},
            {"die-installing", true, Phase::Installing, -1, false},       // recorded, install not started: resume rolls back (nothing to undo)
            {"die-starting", true, Phase::Starting, -1, true},            // installed, not yet confirmed: resume restarts and waits again
            {"die-rollingback", false, Phase::RollingBack, -1, false},
        };
        for (int op = 0; op < 12; ++op) cases << Case{QStringLiteral("crash-op-%1").arg(op), true, std::nullopt, op, false};
        int crashedInside = 0;
        for (const Case &c : cases) {
            const World w = world(c.name, v2, c.healthy);
            SwapRunner first(updraft::test::u8(w.swap));
            SwapFaults f;
            f.dieAfterRecording = c.die;
            f.installCrashAtOp = c.crashAtOp;
            first.setFaults(f);
            const SwapState s1 = first.run();
            if (c.crashAtOp >= 0) {
                if (s1.phase != Phase::Installing) continue;   // the install has fewer ops than that: nothing crashed
                ++crashedInside;
            } else {
                QCOMPARE(s1.phase, *c.die);
            }
            const SwapState s2 = SwapRunner(updraft::test::u8(w.swap)).run();   // the helper started again (by the agent, or by hand)
            QVERIFY2(Phases::isTerminal(s2.phase), qPrintable(c.name));
            const auto tree = snapshot(w.sys);
            if (c.expectNew) {
                QVERIFY2(tree == m_new, qPrintable(c.name + ": expected the new version"));
                QCOMPARE(s2.phase, Phase::Committed);
            } else {
                QVERIFY2(tree == m_old, qPrintable(c.name + ": expected the old version, got " + updraft::test::q(Phases::name(s2.phase)) + " " + updraft::test::q(s2.error)));
                QCOMPARE(s2.phase, Phase::RolledBack);
            }
            checkClean(w);
        }
        QVERIFY2(crashedInside >= 4, "the install crash sweep did not hit enough ops");
    }

    void helperBinaryResumesFromTheDirectory()
    {
        const World w = world("binary", v2, true);
        QProcess p;
        p.start(UPDRAFT_SWAP_EXE, {"--dir", w.swap});
        QVERIFY(p.waitForFinished(60000));
        QVERIFY2(p.exitCode() == 0, p.readAllStandardError().constData());
        QCOMPARE(snapshot(w.sys), m_new);
        QCOMPARE(QProcess::execute(UPDRAFT_SWAP_EXE, {}), 2);   // usage
    }

    void fileJournalSurvivesATornLine()
    {
        const QString path = root + "/torn.jsonl";
        FileJournalSink s(updraft::test::u8(path));
        QVERIFY(s.append({0, 1, "File", "[]", "[]", "pending"}));
        QVERIFY(s.setStatus(1, "done"));
        QVERIFY(s.append({0, 2, "File", "[]", "[]", "pending"}));
        QFile f(path);
        QVERIFY(f.open(QIODevice::Append));
        f.write("{\"t\":\"s\",\"seq\":2,\"sta");   // crash mid-write
        f.close();
        const auto e = s.load();
        QCOMPARE(e.size(), std::size_t(2));
        QCOMPARE(e[0].status, std::string("done"));
        QCOMPARE(e[1].status, std::string("pending"));
        QVERIFY(s.clear());
        QVERIFY(s.load().empty());
    }

    // A journal written by the earlier Qt sink (keys in sorted order, one object per line) reads back the same.
    void installLogJsonMatchesQt()
    {
        QRandomGenerator r(8);
        static const char *texts[] = {"", "file", "dir", "/opt/a b/é", "C:\\Prog\\x", "{\"mime\":\"text/x\"}", "\xf0\x9f\x98\x80", "\xee\x80\x80",
                                      "core", "line\nbreak", "tab\t\"q\"", "\x7f"};
        const auto pick = [&] { return QString::fromUtf8(texts[r.bounded(int(std::size(texts)))]); };
        for (int round = 0; round < 3000; ++round) {
            QJsonArray qt;
            InstallLog mine;
            for (int n = r.bounded(5); n > 0; --n) {
                const reference::Entry e{pick(), pick(), pick(), r.bounded(2) ? pick() : QString()};
                qt.append(reference::toJson(e));
                mine.push_back({e.kind.toStdString(), e.target.toStdString(), e.meta.toStdString(), e.section.toStdString()});
            }
            // what is written: the same bytes as Qt wrote
            QCOMPARE(QJsonDocument(QtJson::toQt(InstallLogEntry::toJson(mine)).toArray()).toJson(QJsonDocument::Compact),
                     QJsonDocument(qt).toJson(QJsonDocument::Compact));
            QCOMPARE(QByteArray::fromStdString(InstallLogEntry::toJson(mine).dump()), QJsonDocument(qt).toJson(QJsonDocument::Compact));
            // what is read: a record Qt wrote, also with odd entries (not objects, fields of other types)
            if (r.bounded(3) == 0) qt.append(r.bounded(2) ? QJsonValue(7) : QJsonValue(QJsonObject{{"kind", 3}, {"target", QJsonArray{}}}));
            const InstallLog back = InstallLogEntry::fromJsonArray(QtJson::fromQt(qt));
            QCOMPARE(qsizetype(back.size()), qt.size());
            for (qsizetype i = 0; i < qt.size(); ++i) {
                const reference::Entry q = reference::fromJson(qt[i].toObject());
                QCOMPARE(QString::fromStdString(back[size_t(i)].kind), q.kind);
                QCOMPARE(QString::fromStdString(back[size_t(i)].target), q.target);
                QCOMPARE(QString::fromStdString(back[size_t(i)].meta), q.meta);
                QCOMPARE(QString::fromStdString(back[size_t(i)].section), q.section);
            }
        }
    }

    void fileJournalReadsTheQtFormat()
    {
        const QString path = root + "/qt.jsonl";
        QVERIFY(updraft::test::writeFile(path,
            "{\"args\":\"[\\\"/opt/a b\\\"]\",\"op\":\"File\",\"seq\":1,\"status\":\"pending\",\"t\":\"e\",\"undo\":\"[{\\\"k\\\":\\\"rm\\\"}]\"}\n"
            "{\"seq\":1,\"status\":\"done\",\"t\":\"s\"}\n"
            "\n"
            "{\"args\":\"[]\",\"op\":\"Exec\",\"seq\":2,\"status\":\"irreversible\",\"t\":\"e\",\"undo\":\"[]\"}\n"));
        const auto e = FileJournalSink(updraft::test::u8(path)).load();
        QCOMPARE(e.size(), std::size_t(2));
        QCOMPARE(e[0].seq, 1);
        QCOMPARE(e[0].op, std::string("File"));
        QCOMPARE(e[0].argsJson, std::string("[\"/opt/a b\"]"));
        QCOMPARE(e[0].undoJson, std::string("[{\"k\":\"rm\"}]"));
        QCOMPARE(e[0].status, std::string("done"));
        QCOMPARE(e[1].status, std::string("irreversible"));
        // and what it writes now, Qt's JSON reader still takes
        FileJournalSink s(updraft::test::u8(root + "/new.jsonl"));
        QVERIFY(s.append({0, 3, "Délete", "[\"x\"]", "[]", "pending"}));
        QFile f(root + "/new.jsonl");
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject o = QJsonDocument::fromJson(f.readLine()).object();
        QCOMPARE(o.value("op").toString(), QStringLiteral("Délete"));
        QCOMPARE(o.value("seq").toInt(), 3);
        QCOMPARE(o.value("t").toString(), QStringLiteral("e"));
    }
};

QTEST_MAIN(TstSwap)
#include "tst_swap.moc"
