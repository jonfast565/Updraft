// M4 exit criteria: publish v1 -> v2 on a fake GitHub, the agent upgrades; recall in the policy -> it downgrades to
// v1 from its package cache; plus the failure modes that matter (bad signatures, replayed policy, corrupt
// packages, failing health checks, crashes mid-install) and the IPC surface.
#include "../support/FakeGitHub.h"
#include "updraft/core/Result.h"
#include "updraft/core/QtJson.h"
#include "updraft/core/QtTime.h"
#include "../support/TestUtil.h"
#include "updraft/agent/AgentService.h"
#include "updraft/ipc_qt/QtIpc.h"

#include <QLocalSocket>
#include "updraft/agent/ServiceUnit.h"
#include "updraft/core/Crypto.h"
#include "updraft/core/Platform.h"
#include "updraft/model/SignedDocument.h"
#include "updraft/package/Package.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/StateJournalSink.h"

#include <QJsonDocument>
#include <QDeadlineTimer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "AgentFixture.h"
#include "updraft/agent/ServiceUnit.h"
#include "updraft/swap/Swap.h"
#include "updraft/base/Process.h"
#include "updraft/core/TrustedPath.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/agent/StatePrep.h"
#include "updraft/base/Xml.h"
#ifndef Q_OS_WIN
#include <csignal>
#endif

namespace {
// The value a launchd plist gives `key` in its top dict: "<element text", e.g. "<true" or "<integer 18".
QString plistValue(const QString &plist, const std::string &key)
{
    updraft::base::XmlElement root;
    std::string error;
    if (!updraft::base::Xml::read(plist.toStdString(), &root, &error) || root.children.empty()) return QString::fromStdString("error " + error);
    const auto &dict = root.children[0].children;
    for (std::size_t i = 0; i + 1 < dict.size(); ++i)
        if (dict[i].name == "key" && dict[i].text == key)
            return QString::fromStdString("<" + dict[i + 1].name + (dict[i + 1].text.empty() ? "" : " " + dict[i + 1].text));
    return {};
}
} // namespace

namespace {
std::string cfgNoKey() { return R"({"policy_repo":"a/b"})"; }
std::string cfgInsecureApi() { return R"({"policy_repo":"a/b","public_key":"k","github_api":"http://evil.example"})"; }
std::string cfgGood() { return R"({"scope":"user","policy_repo":"a/b","public_key":"k","products":[{"name":"p","repo":"o/r","health_check":["x","y"]}]})"; }
std::string cfgBadProduct() { return R"({"policy_repo":"a/b","public_key":"k","products":[{"name":"p"}]})"; }

QByteArray kRaw0() { return R"({"start":"02:00","end":"05:00"})"; }
QByteArray kRaw1() { return R"({"start":"22:00","end":"04:00","days":["sat"]})"; }
QByteArray kRaw2() { return R"({"start":"25:00","end":"x"})"; }
QByteArray kRaw3() { return R"({"start":"01:00","end":"02:00","days":["funday"]})"; }
std::string kRaw4() { return R"({"policy_repo":"a/b","public_key":"k","proxy":"http://p:1","max_bytes_per_sec":524288,"defer_on_metered":false,"maintenance_window":{"start":"01:00","end":"02:00"}})"; }
std::string kRaw5() { return R"({"policy_repo":"a/b","public_key":"k","proxy":"gopher://p"})"; }

} // namespace

namespace {
// Test helpers outside the test class (moc). Failures are reported by leaving UndoSetup::ok false.
#define UVERIFY(c) do { if (!(c)) { qWarning("undoSetup: %s failed: %s", #c, u.err.c_str()); return; } } while (0)
#define UCOMPARE(a, b) UVERIFY((a) == (b))
#define UTRY(c, ms) do { QDeadlineTimer dl(ms); while (!(c) && !dl.hasExpired()) QTest::qWait(20); UVERIFY(c); } while (0)
// Going back to the version installed just before is allowed without that version's consent, but only then.
struct UndoSetup {
    Fixture f;
    std::unique_ptr<AgentEngine> a;
    std::string err;
    bool ok = false;
};
void undoSetup(UndoSetup &u, bool noUndoOn2, int windowHours = 72)
{
    UVERIFY(u.f.init());
    QString why;
    u.f.publish("0.9.0", u.f.makePackage("0.9.0", {{"app.txt", "zero"}}, &why));
    u.f.publish("1.0.0", u.f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
    u.f.noUndo = noUndoOn2;
    u.f.publish("2.0.0", u.f.makePackage("2.0.0", {{"app.txt", "two"}}, &why));
    u.f.noUndo = false;
    u.f.setPolicy(1, "1.0.0");
    AgentConfig cfg = u.f.config();
    cfg.undoWindowHours = windowHours;
    u.a = std::make_unique<TestEngine>(cfg);
    UVERIFY(u.a->start(&u.err));
    UVERIFY(runUntilIdle(*u.a));
    UCOMPARE(u.f.installed(u.a->db()), QStringLiteral("1.0.0"));
    UVERIFY(u.a->install("acme-app", "2.0.0", &u.err));             // the update to undo
    UTRY(!u.a->busy(), 30000);
    UCOMPARE(u.f.installed(u.a->db()), QStringLiteral("2.0.0"));
    u.ok = true;
}
QString lastFailure(AgentEngine &a)
{
    const auto failed = a.db().jobsInState("failed");
    return failed.empty() ? QString() : QString::fromStdString(failed.back().error);
}

#undef UVERIFY
#undef UCOMPARE
#undef UTRY
} // namespace

class TstAgent : public QObject {
    Q_OBJECT
private slots:
    void upgradeThenRecallDowngradesFromCache()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}, {"old-only.txt", "gone in v2"}}, &why);
        QVERIFY2(!v1.pkg.isEmpty(), qPrintable(why));
        const auto v2 = f.makePackage("2.0.0", {{"app.txt", "two"}, {"new.txt", "added in v2"}}, &why);
        QVERIFY2(!v2.pkg.isEmpty(), qPrintable(why));
        f.publish("1.0.0", v1);
        f.publish("2.0.0", v2);

        TestEngine e(f.config());
        std::string err;
        QVERIFY2(e.start(&err), err.c_str());
        EventSpy finished(e);

        // --- push v1, then v2 ---
        f.setPolicy(1, "1.0.0");
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QStringLiteral("1.0.0"));
        QCOMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("one"));

        f.setPolicy(2, "2.0.0");
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QStringLiteral("2.0.0"));
        QCOMPARE(e.db().product("acme-app")->previousVersion, QStringLiteral("1.0.0"));
        QCOMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("two"));
        QVERIFY(QFileInfo::exists(f.instDir() + "/bin/new.txt"));
        QVERIFY2(!QFileInfo::exists(f.instDir() + "/bin/old-only.txt"), "a file the new version no longer ships must be removed");
        QVERIFY(QFileInfo::exists(f.state + "/cache/acme-app-1.0.0-" + Fixture::host() + ".upkg"));

        // progress events were emitted for download and install phases
        QStringList phases;
        for (const auto &args : finished) if (args.at(0).toString() == "jobProgress") phases << args.at(1).toJsonObject().value("phase").toString();
        QVERIFY(phases.contains("download") && phases.contains("install"));

        // --- recall: stable moves back to 1.0.0 and 2.0.0 is recalled ---
        const QByteArray v1Dl = "/dl/" + QByteArray::number(f.pkgAssetId["1.0.0"]);
        const int dlBefore = f.gh.requestsMatching(v1Dl).size();
        f.setPolicy(3, "1.0.0", {}, {"2.0.0"});
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QStringLiteral("1.0.0"));
        QCOMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("one"));
        QVERIFY(QFileInfo::exists(f.instDir() + "/bin/old-only.txt"));
        QVERIFY(!QFileInfo::exists(f.instDir() + "/bin/new.txt"));
        QCOMPARE(f.gh.requestsMatching(v1Dl).size(), dlBefore);   // v1 package restored from the local cache: not downloaded again
        QCOMPARE(e.db().jobsInState("running").size(), 0);

        // --- the policy can only move forward ---
        f.setPolicy(2, "2.0.0");   // a validly signed but older policy (replay)
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QStringLiteral("1.0.0"));
        QVERIFY2(updraft::QtJson::toQt(e.status()).toObject().value("lastCheckError").toString().contains("older"), qPrintable(updraft::QtJson::toQt(e.status()).toObject().value("lastCheckError").toString()));
    }

    void rejectsPoliciesSignedByAnotherKey()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        const auto v1 = f.makePackage("1.0.0", {{"a", "1"}}, &why);
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0", {}, {}, crypto::generateKeyPair().secretKey);
        TestEngine e(f.config());
        std::string err;
        QVERIFY(e.start(&err));
        QVERIFY(runUntilIdle(e));
        QVERIFY(f.installed(e.db()).isEmpty());
        QVERIFY(updraft::QtJson::toQt(e.status()).toObject().value("lastCheckError").toString().contains("rejected"));
        QVERIFY(!QFileInfo::exists(f.instDir()));
    }

    void rejectsTamperedPackagesAndBadManifests()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        const auto v1 = f.makePackage("1.0.0", {{"a", "1"}}, &why);
        f.publish("1.0.0", v1, /*tamperSha=*/true);
        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        std::string err;
        QVERIFY(e.start(&err));
        QVERIFY(runUntilIdle(e));
        QVERIFY2(f.installed(e.db()).isEmpty(), "a package that does not match its signed hash must never be installed");
        QVERIFY(!QFileInfo::exists(f.instDir()));

        // manifest signed by the wrong key
        Fixture g;
        QVERIFY(g.init());
        const auto p = g.makePackage("1.0.0", {{"a", "1"}}, &why);
        g.publish("1.0.0", p, false, crypto::generateKeyPair().secretKey);
        g.setPolicy(1, "1.0.0");
        TestEngine e2(g.config());
        QVERIFY(e2.start(&err));
        QVERIFY(runUntilIdle(e2));
        QVERIFY(g.installed(e2.db()).isEmpty());
        QVERIFY(updraft::QtJson::toQt(e2.history(20)).toArray().at(0).toObject().value("message").toString().contains("signature") ||
                updraft::QtJson::toQt(e2.history(20)).toArray().at(1).toObject().value("message").toString().contains("signature"));
    }

    void failingHealthCheckRollsBackAutomatically()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        const auto v2 = f.makePackage("2.0.0", {{"app.txt", "two"}}, &why);
        f.publish("1.0.0", v1);
        f.publish("2.0.0", v2);
        std::string err;
        {
            TestEngine a(f.config({CMAKE_COMMAND_PATH, "-E", "true"}));
            QVERIFY(a.start(&err));
            f.setPolicy(1, "1.0.0");
            QVERIFY(runUntilIdle(a));
            QCOMPARE(f.installed(a.db()), QStringLiteral("1.0.0"));
        }
        TestEngine b(f.config({CMAKE_COMMAND_PATH, "-E", "false"}));
        QVERIFY(b.start(&err));
        f.setPolicy(2, "2.0.0");
        QVERIFY(runUntilIdle(b));
        QTRY_VERIFY_WITH_TIMEOUT(!b.busy(), 30000);
        QCOMPARE(f.installed(b.db()), QStringLiteral("1.0.0"));
        QCOMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("one"));
        bool sawHealth = false;
        for (const auto &v : updraft::QtJson::toQt(b.history(50)).toArray()) sawHealth |= v.toObject().value("message").toString().contains("health check");
        QVERIFY(sawHealth);
    }

    // A health check that cannot even start is a failed check (rolled back), not a job that waits forever.
    void healthCheckThatCannotStartRollsBack()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why; std::string err;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", {{"app.txt", "two"}}, &why));
        {
            TestEngine a(f.config());
            QVERIFY(a.start(&err));
            f.setPolicy(1, "1.0.0");
            QVERIFY(runUntilIdle(a));
        }
        TestEngine b(f.config({f.root + "/no-such-health-check"}));
        QVERIFY(b.start(&err));
        f.setPolicy(2, "2.0.0");
        QVERIFY(runUntilIdle(b));
        QTRY_VERIFY_WITH_TIMEOUT(!b.busy(), 30000);
        QCOMPARE(f.installed(b.db()), QStringLiteral("1.0.0"));
        bool sawReason = false;
        for (const auto &v : updraft::QtJson::toQt(b.history(50)).toArray()) sawReason |= v.toObject().value("message").toString().contains("health check failed (could not start)");
        QVERIFY(sawReason);
    }

    // ---------- delta updates ----------
    void deltaUpdateDownloadsOnlyTheDifference()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why; std::string err;
        QByteArray big(300'000, Qt::Uninitialized);
        QRandomGenerator rng(5);
        for (char &c : big) c = char(rng.bounded(256u));
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}, {"big.bin", big}}, &why);
        const auto v2 = f.makePackage("2.0.0", {{"app.txt", "two"}, {"big.bin", big}}, &why);
        const auto v3 = f.makePackage("3.0.0", {{"app.txt", "three"}, {"big.bin", big}}, &why);
        f.publish("1.0.0", v1);
        QVERIFY(pkg::Delta::make(QString(v1.path).toStdString(), QString(v2.path).toStdString(), QString(f.root + "/d12.udelta").toStdString(), 5).ok());
        QVERIFY(f.publishWithDelta("2.0.0", v2, "1.0.0", f.root + "/d12.udelta"));
        QVERIFY(pkg::Delta::make(QString(v2.path).toStdString(), QString(v3.path).toStdString(), QString(f.root + "/d23.udelta").toStdString(), 5).ok());
        // 3.0.0's delta is served damaged: the hash check must reject it and the agent must fall back to the full package
        QVERIFY(f.publishWithDelta("3.0.0", v3, "2.0.0", f.root + "/d23.udelta", QByteArray(readAll(f.root + "/d23.udelta")).replace(30, 4, "ZZZZ")));

        TestEngine a(f.config());
        QVERIFY(a.start(&err));
        f.setPolicy(1, "1.0.0");
        QVERIFY(runUntilIdle(a));
        QCOMPARE(f.installed(a.db()), QStringLiteral("1.0.0"));

        f.setPolicy(2, "2.0.0");
        QVERIFY(runUntilIdle(a));
        QCOMPARE(f.installed(a.db()), QStringLiteral("2.0.0"));
        QCOMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("two"));
        QCOMPARE(f.gh.requestsMatching("/dl/" + QByteArray::number(f.pkgAssetId["2.0.0"])).size(), 0);   // full package never fetched
        QCOMPARE(f.gh.requestsMatching("/dl/" + QByteArray::number(f.deltaAssetId["2.0.0"])).size() > 0, true);
        QCOMPARE(crypto::sha256Hex(readAll(f.state + "/cache/acme-app-2.0.0-" + Fixture::host() + ".upkg")), v2.sha);   // rebuilt byte-for-byte

        f.setPolicy(3, "3.0.0");
        QVERIFY(runUntilIdle(a));
        QCOMPARE(f.installed(a.db()), QStringLiteral("3.0.0"));
        QCOMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("three"));
        QVERIFY(f.gh.requestsMatching("/dl/" + QByteArray::number(f.pkgAssetId["3.0.0"])).size() > 0);   // fell back to the full package
    }

    void deltaIsSkippedWhenTheBasePackageIsNotCached()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why; std::string err;
        QByteArray big(100'000, Qt::Uninitialized);
        QRandomGenerator rng(6);
        for (char &c : big) c = char(rng.bounded(256u));
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}, {"big.bin", big}}, &why);
        const auto v2 = f.makePackage("2.0.0", {{"app.txt", "two"}, {"big.bin", big}}, &why);
        f.publish("1.0.0", v1);
        QVERIFY(pkg::Delta::make(QString(v1.path).toStdString(), QString(v2.path).toStdString(), QString(f.root + "/d.udelta").toStdString(), 5).ok());
        QVERIFY(f.publishWithDelta("2.0.0", v2, "1.0.0", f.root + "/d.udelta"));
        TestEngine a(f.config());
        QVERIFY(a.start(&err));
        f.setPolicy(1, "1.0.0");
        QVERIFY(runUntilIdle(a));
        QDir(f.state + "/cache").removeRecursively();                  // e.g. cleaned by the user: no base to apply the delta to
        QDir().mkpath(f.state + "/cache");
        f.setPolicy(2, "2.0.0");
        QVERIFY(runUntilIdle(a));
        QCOMPARE(f.installed(a.db()), QStringLiteral("2.0.0"));
        QCOMPARE(f.gh.requestsMatching("/dl/" + QByteArray::number(f.deltaAssetId["2.0.0"])).size(), 0);
    }

    // ---------- self-update (hand-off to updraft-swap) ----------
private:
    // 1.0.0 is installed normally; the agent's config then marks the product as the agent itself.
    struct SelfWorld {
        Fixture f;
        AgentConfig cfg;
        QString swapDir;
    };
    static bool selfWorld(SelfWorld &w, int swapTimeoutMs)
    {
        if (!w.f.init()) return false;
        QString why; std::string err;
        const auto v1 = w.f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        const auto v2 = w.f.makePackage("2.0.0", {{"app.txt", "two"}}, &why);
        w.f.publish("1.0.0", v1);
        w.f.publish("2.0.0", v2);
        w.cfg = w.f.config();
        {
            TestEngine a(w.cfg);
            if (!a.start(&err)) return false;
            w.f.setPolicy(1, "1.0.0");
            if (!runUntilIdle(a) || w.f.installed(a.db()) != u"1.0.0") return false;
        }
        w.cfg.products[0].self = true;
        w.cfg.products[0].selfConfirmMs = 300;
        w.cfg.products[0].selfSwapTimeoutMs = swapTimeoutMs;
        w.cfg.swapHelper = UPDRAFT_SWAP_EXE;
        w.cfg.selfAgentPid = -1;                                     // this test process never exits: do not wait for it
        w.cfg.selfRestartCommand = {CMAKE_COMMAND_PATH, "-E", "true"};   // "the service manager restarts the agent"
        w.cfg.selfStopCommand = {CMAKE_COMMAND_PATH, "-E", "true"};
        w.swapDir = QString::fromStdString(swap::SwapDir::forStateDir(w.cfg.stateDir));
        return true;
    }
    static QString swapPhase(const QString &dir)
    {
        const auto st = swap::SwapDir(dir.toStdString()).readState();
        if (st && st->phase == swap::Phase::Failed) qWarning() << "swap failed:" << st->error.c_str();
        return st ? QString::fromStdString(swap::Phases::name(st->phase)) : QString();
    }
    static void handOff(SelfWorld &w, QStringList *restarts)
    {
        std::string err;
        TestEngine a(w.cfg);
        a.setRestartHook([&](const std::string &p) { *restarts << QString::fromStdString(p); });
        QVERIFY(a.start(&err));
        w.f.setPolicy(2, "2.0.0");
        QVERIFY(runUntilIdle(a));
        QCOMPARE(*restarts, QStringList{"acme-app"});
        QCOMPARE(f_installed(w, a), QStringLiteral("1.0.0"));        // not recorded until the helper is done
        QCOMPARE(a.db().jobsInState("handedoff").size(), qsizetype(1));
        QVERIFY(QFileInfo::exists(QString::fromStdString(swap::SwapDir(w.swapDir.toStdString()).helperCopy())));   // the helper runs from the state dir
    }
    static QString f_installed(SelfWorld &w, AgentEngine &a) { return w.f.installed(a.db()); }

private slots:

    void selfUpdateIsHandedOffAndConfirmedByTheNewAgent()
    {
        SelfWorld w;
        QVERIFY(selfWorld(w, 30000));
        QStringList restarts;
        handOff(w, &restarts);
        QTRY_COMPARE_WITH_TIMEOUT(swapPhase(w.swapDir), QStringLiteral("starting"), 30000);
        QCOMPARE(readAll(w.f.instDir() + "/bin/app.txt"), QByteArray("two"));     // installed, not yet committed
        // the service manager starts the new binary: it holds, confirms after selfConfirmMs, the helper commits
        std::string err;
        TestEngine b(w.cfg);
        EventSpy confirmed(b);
        QVERIFY(b.start(&err));
        QTRY_VERIFY_WITH_TIMEOUT(!QFileInfo::exists(w.swapDir), 30000);
        QCOMPARE(w.f.installed(b.db()), QStringLiteral("2.0.0"));
        QCOMPARE(readAll(w.f.instDir() + "/bin/app.txt"), QByteArray("two"));
        bool sawConfirm = false;
        for (const auto &e : confirmed) sawConfirm |= e[0].toString() == u"selfUpdateConfirmed";
        QVERIFY(sawConfirm);
        QCOMPARE(b.db().jobsInState("handedoff").size(), qsizetype(0));
        QVERIFY(!b.db().jobsInState("succeeded").empty());
        QVERIFY(runUntilIdle(b));                                             // and it works normally again
        QCOMPARE(w.f.installed(b.db()), QStringLiteral("2.0.0"));
    }

    void selfUpdateThatIsNeverConfirmedIsRolledBackByTheHelper()
    {
        SelfWorld w;
        QVERIFY(selfWorld(w, 1500));
        QStringList restarts;
        handOff(w, &restarts);
        // the new agent never comes up: the helper times out and puts 1.0.0 back on its own
        QTRY_COMPARE_WITH_TIMEOUT(swapPhase(w.swapDir), QStringLiteral("rolledBack"), 30000);
        QCOMPARE(readAll(w.f.instDir() + "/bin/app.txt"), QByteArray("one"));
        std::string err;
        TestEngine c(w.cfg);
        QVERIFY(c.start(&err));                                               // the old agent records the outcome
        QVERIFY(!QFileInfo::exists(w.swapDir));
        QCOMPARE(w.f.installed(c.db()), QStringLiteral("1.0.0"));
        QCOMPARE(c.db().setting("self.bad.acme-app"), std::string("2.0.0"));
        QCOMPARE(c.db().jobsInState("rolledback").size(), qsizetype(1));
        QVERIFY(runUntilIdle(c));                                             // policy still says 2.0.0: not retried on its own
        QCOMPARE(w.f.installed(c.db()), QStringLiteral("1.0.0"));
        QVERIFY(!QFileInfo::exists(w.swapDir));
    }

#ifndef Q_OS_WIN
    void helperThatDiedIsResumedByTheNextAgent()
    {
        SelfWorld w;
        QVERIFY(selfWorld(w, 30000));
        QStringList restarts;
        handOff(w, &restarts);
        QTRY_COMPARE_WITH_TIMEOUT(swapPhase(w.swapDir), QStringLiteral("starting"), 30000);
        const qint64 pid = swap::SwapDir(w.swapDir.toStdString()).readState()->helperPid;
        QVERIFY(pid > 0);
        ::kill(pid_t(pid), SIGKILL);                                          // the helper dies while it waits
        QTRY_VERIFY(!base::Process::isAlive(pid));
        std::string err;
        TestEngine b(w.cfg);                                                 // the new agent finds it dead, restarts it, confirms
        QVERIFY(b.start(&err));
        QTRY_VERIFY_WITH_TIMEOUT(!QFileInfo::exists(w.swapDir), 30000);
        QCOMPARE(w.f.installed(b.db()), QStringLiteral("2.0.0"));
    }
#endif

    void serviceUnitsLetTheHelperOutliveTheAgent()
    {
        ServiceSpec s{"/opt/updraft/bin/updraftd", "/etc/updraft/agent.json", Scope::System, {}};
        QVERIFY(updraft::test::q(ServiceUnit::systemdUnit(s)).contains("\nKillMode=process\n"));
        const QString plist = updraft::test::q(ServiceUnit::launchdPlist(s));
        QCOMPARE(plistValue(plist, "AbandonProcessGroup"), QString("<true"));
        QVERIFY(!ServiceUnit::defaultRestartCommand(Scope::System).empty());
        // an explicit umask, so installed software stays readable whatever started the service
        QVERIFY(updraft::test::q(ServiceUnit::systemdUnit(s)).contains("\nUMask=0022\n"));
        QCOMPARE(plistValue(plist, "Umask"), QString("<integer 18"));
    }

    // ---------- security ----------
    void ipcChangesNeedAPrivilegedPeer()
    {
        using ipc::Peer;
        const Peer stranger{true, 4242, false, false}, owner{true, 501, true, false}, root{true, 0, false, true}, unknown{};
        for (const char *m : {"status", "listProducts", "history", "checkNow"}) QVERIFY(AgentService::authorize(m, stranger).empty());
        for (const char *m : {"install", "rollback", "setChannel", "pause", "resume", "cancel", "whatever"}) {
            QVERIFY(!AgentService::authorize(m, stranger).empty());
            QVERIFY(!AgentService::authorize(m, unknown).empty());
            QVERIFY(AgentService::authorize(m, owner).empty());
            QVERIFY(AgentService::authorize(m, root).empty());
        }
        // over the socket: the OS-reported identity is used (here replaced by an unprivileged one), not anything sent
        Fixture f;
        QVERIFY(f.init());
        AgentConfig cfg = f.config();
        TestService svc(cfg);
        svc.setPeerLookup([&](std::intptr_t) { return stranger; });
        std::string err;
        QVERIFY2(svc.start(&err), err.c_str());
        ipc_qt::IpcClient client;
        client.connectTo(QString::fromStdString(cfg.ipcName));
        QVERIFY(client.waitConnected());
        QVERIFY(client.callSync("status").error.isEmpty());
        QVERIFY(client.callSync("pause").error.contains("administrator"));
        QVERIFY(client.callSync("install", {{"product", "acme-app"}, {"version", "1.0.0"}}).error.contains("administrator"));
        QVERIFY(!svc.engine().paused());
        // the real lookup identifies this test process as the daemon's own user
        AgentConfig cfg2 = f.config();
        cfg2.ipcName += "-2";
        cfg2.stateDir += "-2";
        TestService svc2(cfg2);
        QVERIFY2(svc2.start(&err), err.c_str());
        ipc_qt::IpcClient c2;
        c2.connectTo(QString::fromStdString(cfg2.ipcName));
        QVERIFY(c2.waitConnected());
        QVERIFY2(c2.callSync("pause").error.isEmpty(), qPrintable(c2.callSync("pause").error));
        QVERIFY(svc2.engine().paused());
    }

    void manualInstallOfARecalledVersionIsRefused()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why; std::string err;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", {{"app.txt", "two"}}, &why));
        f.setPolicy(1, "2.0.0", "1.0.0", {"1.0.0"});
        TestEngine a(f.config());
        QVERIFY(a.start(&err));
        QVERIFY(runUntilIdle(a));
        QCOMPARE(f.installed(a.db()), QStringLiteral("2.0.0"));
        QVERIFY(!a.install("acme-app", "1.0.0", &err));
        QVERIFY2(updraft::base::Text::contains(err, "recalled"), err.c_str());
        QVERIFY(!a.rollback("acme-app", "1.0.0", &err));
        QVERIFY2(updraft::base::Text::contains(err, "recalled"), err.c_str());
        QVERIFY(!a.rollback("acme-app", "3.0.0", &err));                  // "rollback" to a newer version
        QVERIFY2(updraft::base::Text::contains(err, "not older"), err.c_str());
    }

    void manualDowngradeNeedsThePublishersConsent()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why; std::string err;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.allowDowngrade = true;
        f.publish("1.5.0", f.makePackage("1.5.0", {{"app.txt", "one and a half"}}, &why));
        f.allowDowngrade = false;
        f.publish("2.0.0", f.makePackage("2.0.0", {{"app.txt", "two"}}, &why));
        f.setPolicy(1, "2.0.0");
        TestEngine a(f.config());
        QVERIFY(a.start(&err));
        QVERIFY(runUntilIdle(a));
        QCOMPARE(f.installed(a.db()), QStringLiteral("2.0.0"));
        EventSpy done(a);
        QVERIFY(a.rollback("acme-app", "1.0.0", &err));                 // accepted, then refused by 1.0.0's manifest
        QTRY_VERIFY_WITH_TIMEOUT(!a.busy(), 30000);
        QCOMPARE(f.installed(a.db()), QStringLiteral("2.0.0"));
        QVERIFY(!a.db().jobsInState("failed").empty());
        QVERIFY(a.install("acme-app", "1.5.0", &err));                  // published with --allow-downgrade
        QTRY_VERIFY_WITH_TIMEOUT(!a.busy(), 30000);
        QCOMPARE(f.installed(a.db()), QStringLiteral("1.5.0"));
    }

    void undoingARecentUpdateNeedsNoConsent()
    {
        UndoSetup u;
        undoSetup(u, false);
        QVERIFY(u.ok);
        AgentEngine &a = *u.a;
        QVERIFY(a.rollback("acme-app", "1.0.0", &u.err));               // 1.0.0 has no downgrade_allowed
        QTRY_VERIFY_WITH_TIMEOUT(!a.busy(), 30000);
        QCOMPARE(u.f.installed(a.db()), QStringLiteral("1.0.0"));
        QVERIFY2(a.db().jobsInState("failed").empty(), qPrintable(lastFailure(a)));
        // No chain: from 1.0.0 the "previous" is now 2.0.0, so 0.9.0 still needs its own consent.
        QVERIFY(a.rollback("acme-app", "0.9.0", &u.err));
        QTRY_VERIFY_WITH_TIMEOUT(!a.busy(), 30000);
        QCOMPARE(u.f.installed(a.db()), QStringLiteral("1.0.0"));
        QVERIFY2(lastFailure(a).contains("not the version installed before"), qPrintable(lastFailure(a)));
    }

    void undoRefusedWhenTheReleaseSaysNoUndo()
    {
        UndoSetup u;
        undoSetup(u, true);
        QVERIFY(u.ok);
        QVERIFY(u.a->rollback("acme-app", "1.0.0", &u.err));
        QTRY_VERIFY_WITH_TIMEOUT(!u.a->busy(), 30000);
        QCOMPARE(u.f.installed(u.a->db()), QStringLiteral("2.0.0"));
        QVERIFY2(lastFailure(*u.a).contains("--no-undo"), qPrintable(lastFailure(*u.a)));
    }

    void undoRefusedAfterTheWindowOrWhenTurnedOff()
    {
        {
            UndoSetup u;
            undoSetup(u, false);
            QVERIFY(u.ok);
            // pretend 2.0.0 went in four days ago
            QVERIFY(u.a->db().connection().execute("UPDATE jobs SET finished = ? WHERE to_ver = '2.0.0'",
                                                   {QDateTime::currentDateTimeUtc().addDays(-4).toString(Qt::ISODateWithMs).toStdString()}));
            QVERIFY(u.a->rollback("acme-app", "1.0.0", &u.err));
            QTRY_VERIFY_WITH_TIMEOUT(!u.a->busy(), 30000);
            QCOMPARE(u.f.installed(u.a->db()), QStringLiteral("2.0.0"));
            QVERIFY2(lastFailure(*u.a).contains("hours ago"), qPrintable(lastFailure(*u.a)));
        }
        {
            UndoSetup u;
            undoSetup(u, false, 0);
            QVERIFY(u.ok);
            QVERIFY(u.a->rollback("acme-app", "1.0.0", &u.err));
            QTRY_VERIFY_WITH_TIMEOUT(!u.a->busy(), 30000);
            QCOMPARE(u.f.installed(u.a->db()), QStringLiteral("2.0.0"));
            QVERIFY2(lastFailure(*u.a).contains("turned off"), qPrintable(lastFailure(*u.a)));
        }
    }

    void undoToARecalledVersionIsStillRefused()
    {
        UndoSetup u;
        undoSetup(u, false);
        QVERIFY(u.ok);
        u.f.setPolicy(2, "2.0.0", {}, {"1.0.0"});                        // 1.0.0 recalled
        u.a->checkNow();
        QVERIFY(runUntilIdle(*u.a));
        QVERIFY(!u.a->rollback("acme-app", "1.0.0", &u.err));
        QVERIFY2(updraft::base::Text::contains(u.err, "recalled"), u.err.c_str());
    }

    void cachePruningLeavesOtherProductsAlone()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why; std::string err;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", {{"app.txt", "two"}}, &why));
        AgentConfig cfg = f.config();
        cfg.keepPackages = 1;
        TestEngine a(cfg);
        QVERIFY(a.start(&err));
        const QString other = QString::fromStdString(cfg.stateDir + "/cache/acme-app-helper-1.0.0-" + cfg.platform + ".upkg");
        QVERIFY(updraft::test::writeFile(other, "another product's offline-rollback package"));
        f.setPolicy(1, "1.0.0");
        QVERIFY(runUntilIdle(a));
        f.setPolicy(2, "2.0.0");
        QVERIFY(runUntilIdle(a));
        QCOMPARE(f.installed(a.db()), QStringLiteral("2.0.0"));
        QVERIFY2(QFileInfo::exists(other), "pruning acme-app must not delete acme-app-helper's packages");
    }

#ifndef Q_OS_WIN
    void privilegedPathsMustBeOursAlone()
    {
        QTemporaryDir d;
        const QString open = d.path() + "/open", link = d.path() + "/link", fine = d.path() + "/fine";
        QVERIFY(QDir().mkpath(open) && QDir().mkpath(fine));
        QFile::setPermissions(open, QFile::Permissions(0x7777));   // rwx for everyone
        QVERIFY(QFile::link(fine, link));
        QString why;
        QVERIFY(!isTrustedPath(open, &why) && why.contains("written by other users"));
        QVERIFY(!isTrustedPath(link, &why) && why.contains("symbolic link"));
        QVERIFY(!isTrustedPath(d.path() + "/missing", &why));
        QVERIFY2(isTrustedPath(fine, &why), qPrintable(why));
        QVERIFY2(makePrivateDir(open, 0700, &why), qPrintable(why));        // ours: tightened
        QCOMPARE(QFileInfo(open).permissions() & (QFile::WriteGroup | QFile::WriteOther | QFile::ReadOther), QFile::Permissions());
        QVERIFY(!makePrivateDir(link, 0700, &why));                          // a link is never followed
        // the agent refuses a state directory that is a link, and runs no helper from an untrusted swap directory
        Fixture f;
        QVERIFY(f.init());
        AgentConfig cfg = f.config();
        QVERIFY(QFile::link(fine, QString::fromStdString(cfg.stateDir + "-link")));
        cfg.stateDir += "-link";
        TestEngine a(cfg);
        std::string err;
        QVERIFY(!a.start(&err));
        QVERIFY2(updraft::base::Text::contains(err, "unsafe state directory"), err.c_str());
    }
#endif

#ifndef Q_OS_WIN
    void stateDirectoryIsLockedDownBeforeFirstStart()
    {
        QTemporaryDir d;
        const QString state = d.path() + "/Updraft", sample = d.path() + "/sample.json";
        QVERIFY(updraft::test::writeFile(sample, "{}"));
        QVERIFY(updraft::test::writeFile(state + "/state.db", "ours"));
        QVERIFY(updraft::test::writeFile(state + "/cache/x.upkg.part", "theirs?"));
        QVERIFY(QFile::link(d.path(), state + "/swap"));
        QFile::setPermissions(state, QFile::Permissions(0x7777));
        QFile::setPermissions(state + "/state.db", QFile::ReadOwner | QFile::WriteOwner);
        QFile::setPermissions(state + "/cache/x.upkg.part", QFile::Permissions(0x6666));
        std::vector<std::string> done;
        std::string err;
        QVERIFY2(StatePrep::prepare(updraft::test::u8(state), updraft::test::u8(state + "/agent.json"), updraft::test::u8(sample), &done, &err), err.c_str());
        QVERIFY(base::TrustedPath::isTrusted(updraft::test::u8(state), &err));
        QVERIFY(QFileInfo::exists(state + "/state.db"));                   // ours and private: kept
        QVERIFY(!QFileInfo::exists(state + "/cache/x.upkg.part"));
        QVERIFY(!QFileInfo(state + "/swap").isSymLink());
        QVERIFY(QFileInfo::exists(state + "/agent.json"));
        QVERIFY2(done.size() >= 3, base::Text::join(done, "\n").c_str());
        // a second run finds nothing to do; a trusted config is kept as it is
        QVERIFY(updraft::test::writeFile(state + "/agent.json", "{\"edited\":1}"));
        QFile::setPermissions(state + "/agent.json", QFile::ReadOwner | QFile::WriteOwner);
        done.clear();
        QVERIFY2(StatePrep::prepare(updraft::test::u8(state), updraft::test::u8(state + "/agent.json"), updraft::test::u8(sample), &done, &err), err.c_str());
        QVERIFY2(done.empty(), base::Text::join(done, "\n").c_str());
        QCOMPARE(updraft::test::readAll(state + "/agent.json"), QByteArray("{\"edited\":1}"));
        // a state "directory" that is a link is moved aside whole and created anew
        const QString linked = d.path() + "/linked";
        QVERIFY(QFile::link(state, linked));
        QVERIFY2(StatePrep::prepare(updraft::test::u8(linked), {}, {}, &done, &err), err.c_str());
        QVERIFY(QFileInfo(linked).isDir() && !QFileInfo(linked).isSymLink());
        QVERIFY(QFileInfo::exists(state + "/state.db"));                   // the link's target was not touched
    }
#endif

    void interruptedInstallIsRolledBackOnRestart()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        const auto v1 = f.makePackage("1.0.0", {{"a.txt", "1"}, {"b.txt", "2"}, {"c.txt", "3"}}, &why);
        QVERIFY(!v1.pkg.isEmpty());
        QDir().mkpath(f.state);
        int jobId = 0;
        {   // a previous daemon died ("power loss") in the middle of an install
            StateDb db;
            QVERIFY(db.open((f.state + "/updraft.db").toStdString()));
            jobId = db.createJob("acme-app", "install", "", "1.0.0");
            uds::CompileOptions co;
            co.target = *uds::Target::parse(updraft::test::u8(Fixture::host()));
            co.payloadDir = updraft::test::u8(f.root + "/payload-1.0.0");
            const auto compiled = uds::compileSource("t", QByteArray("Product \"acme-app\"\nName \"A\"\nVersion \"1.0.0\"\nInstallDir \"$HOME/acme\"\nSection \"s\" S /required\n  SetOutPath \"$INSTDIR\"\n  File /r \"bin\"\nSectionEnd\n"), co);
            QVERIFY(compiled.ok());
            uds::StateJournalSink sink(&db, jobId);
            uds::RunOptions o;
            o.system = uds::SystemContext::sandbox((f.root + "/sys").toStdString());
            o.system.home = (f.root + "/home").toStdString();
            o.payloadDir = updraft::test::u8(QString::fromStdString(co.payloadDir));
            o.journalSink = &sink;
            o.backupDir = updraft::test::u8(QString::fromStdString(uds::Journal::backupDirFor(f.state.toStdString(), jobId)));
            o.fault.crashAtOp = 1;
            const auto r = uds::Interpreter::run(*compiled.program, o);
            QVERIFY(r.crashed);
            QVERIFY(QFileInfo::exists(f.instDir()));   // partial install is on disk
        }
        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        std::string err;
        QVERIFY2(e.start(&err), err.c_str());   // start() repairs interrupted jobs
        QCOMPARE(e.db().job(jobId)->state, QStringLiteral("rolledback"));
        QVERIFY2(!QFileInfo::exists(f.instDir() + "/bin/a.txt"), "the partial install must be undone");
    }

    void ipcDrivesTheEngine()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        TestService svc(cfg);
        std::string err;
        QVERIFY2(svc.start(&err), err.c_str());

        ipc_qt::IpcClient client;
        QStringList events;
        connect(&client, &ipc_qt::IpcClient::event, &client, [&](const QString &n, const QJsonObject &) { events << n; });
        client.connectTo(QString::fromStdString(cfg.ipcName));
        QVERIFY(client.waitConnected());

        QCOMPARE(client.callSync("status").result.value("state").toString(), QStringLiteral("idle"));
        QVERIFY(!client.callSync("nonsense").error.isEmpty());
        QVERIFY(!client.callSync("install", {{"product", "ghost"}, {"version", "1.0.0"}}).error.isEmpty());
        QVERIFY(!client.callSync("rollback", {{"product", "acme-app"}}).error.isEmpty());   // nothing to roll back to yet

        QVERIFY(client.callSync("checkNow").error.isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(events.contains("jobFinished"), 30000);
        QVERIFY(events.contains("jobProgress"));
        const auto products = client.callSync("listProducts").result.value("products").toArray();
        QCOMPARE(products.at(0).toObject().value("installed").toString(), QStringLiteral("1.0.0"));
        QVERIFY(client.callSync("history", {{"limit", 10}}).result.value("events").toArray().size() > 0);
        QVERIFY(client.callSync("pause").error.isEmpty());
        QVERIFY(svc.engine().paused());

        // a peer that never sends a newline cannot make the daemon buffer without bound
        QLocalSocket rude;
        rude.connectToServer(QString::fromStdString(cfg.ipcName));
        QVERIFY(rude.waitForConnected());
        for (int i = 0; i < 20 && rude.state() == QLocalSocket::ConnectedState; ++i) {
            rude.write(QByteArray(200 * 1024, 'x'));
            rude.waitForBytesWritten(200);
            QTest::qWait(20);
        }
        QTRY_VERIFY_WITH_TIMEOUT(rude.state() != QLocalSocket::ConnectedState, 5000);
    }

    void serviceDefinitionsAreWellFormed()
    {
        ServiceSpec s;
        s.exePath = "/opt/Up & Draft/updraftd";
        s.configPath = "/etc/updraft/agent.json";
        const QString plist = updraft::test::q(ServiceUnit::launchdPlist(s));
        QVERIFY(plist.contains("<string>com.updraft.agent</string>"));
        QVERIFY2(plist.contains("Up &amp; Draft"), "paths must be XML-escaped");
        QVERIFY(plist.contains("<key>KeepAlive</key>"));
        const QString unit = updraft::test::q(ServiceUnit::systemdUnit(s));
        QVERIFY(unit.contains("ExecStart=\"/opt/Up & Draft/updraftd\" --foreground --config /etc/updraft/agent.json"));
        QVERIFY(unit.contains("WantedBy=multi-user.target"));
        s.scope = Scope::User;
        QVERIFY(updraft::test::q(ServiceUnit::systemdUnit(s)).contains("WantedBy=default.target"));
        QVERIFY(updraft::test::q(ServiceUnit::launchdPlist(s)).contains("com.updraft.agent.user"));
        QVERIFY(updraft::test::q(ServiceUnit::windowsServiceCommand(s)).contains("--service"));
    }

    // install_mode "ask": download and verify, then wait; approve installs from the cache, skip never offers that
    // version again, the policy's force_after_hours ends the wait, and recalls are never held.
    void askModeWaitsForApproval()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        const auto v1 = f.makePackage("1.0.0", {{"a", "1"}}, &why);
        const auto v2 = f.makePackage("2.0.0", {{"a", "2"}}, &why);
        const auto v3 = f.makePackage("3.0.0", {{"a", "3"}}, &why);
        f.notes = "## What's new\n\n- Faster *sync*\n- [Changelog](https://example.com/changes)";
        f.publish("1.0.0", v1);
        f.notes.clear();
        f.publish("2.0.0", v2);
        f.publish("3.0.0", v3);
        AgentConfig cfg = f.config();
        cfg.installMode = "ask";
        TestEngine e(cfg);
        std::string err;
        QVERIFY(e.start(&err));
        QDateTime now(QDate(2026, 12, 16), QTime(12, 0));
        e.setClock([&] { return updraft::QtTime::toStd(now); });
        EventSpy events(e);

        f.setPolicy(1, "1.0.0");
        QVERIFY(runUntilIdle(e));
        QVERIFY2(f.installed(e.db()).isEmpty(), "ask mode must not install on its own");
        QJsonObject p = updraft::QtJson::toQt(e.products()).toArray().at(0).toObject();
        QCOMPARE(p.value("installMode").toString(), QString("ask"));
        QCOMPARE(p.value("state").toString(), QString("awaiting-approval"));
        QCOMPARE(p.value("pending").toObject().value("version").toString(), QString("1.0.0"));
        QVERIFY(p.value("pending").toObject().value("notes").toString().contains("Faster *sync*"));
        QVERIFY(QFileInfo::exists(f.state + "/cache/acme-app-1.0.0-" + Fixture::host() + ".upkg"));
        bool told = false;
        for (const auto &a : events) if (a.at(0).toString() == "approvalNeeded") told = a.at(1).toJsonObject().value("notify").toBool();
        QVERIFY(told);
        QCOMPARE(e.db().recentJobs(1).at(0).state, QString("awaiting-approval"));

        // another check: still waiting, nothing downloaded again
        const QByteArray dl1 = "/dl/" + QByteArray::number(f.pkgAssetId["1.0.0"]);
        const int before = f.gh.requestsMatching(dl1).size();
        QVERIFY(runUntilIdle(e));
        QVERIFY(f.installed(e.db()).isEmpty());
        QCOMPARE(f.gh.requestsMatching(dl1).size(), before);

        // "tonight" needs a maintenance window
        QVERIFY(!e.approve("acme-app", "1.0.0", "window", &err));
        QVERIFY2(updraft::base::Text::contains(err, "no maintenance window"), err.c_str());
        QVERIFY(!e.approve("acme-app", "9.9.9", "now", &err));
        QVERIFY(e.approve("acme-app", "1.0.0", "now", &err));
        QTRY_VERIFY_WITH_TIMEOUT(!e.busy(), 30000);
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
        QCOMPARE(f.gh.requestsMatching(dl1).size(), before);   // installed from the verified download
        QVERIFY(!updraft::QtJson::toQt(e.products()).toArray().at(0).toObject().contains("pending"));

        // skip: 2.0.0 is never offered again
        f.setPolicy(2, "2.0.0");
        QVERIFY(runUntilIdle(e));
        QCOMPARE(updraft::QtJson::toQt(e.products()).toArray().at(0).toObject().value("pending").toObject().value("version").toString(), QString("2.0.0"));
        QVERIFY(e.skip("acme-app", "2.0.0", &err));
        QVERIFY(runUntilIdle(e));
        p = updraft::QtJson::toQt(e.products()).toArray().at(0).toObject();
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
        QVERIFY(!p.contains("pending"));
        QCOMPARE(p.value("skipped").toString(), QString("2.0.0"));

        // a security fix: waits at most 24 hours
        f.forceAfterHours = 24;
        f.setPolicy(3, "3.0.0");
        QVERIFY(runUntilIdle(e));
        p = updraft::QtJson::toQt(e.products()).toArray().at(0).toObject();
        QCOMPARE(p.value("pending").toObject().value("version").toString(), QString("3.0.0"));
        QCOMPARE(QDateTime::fromString(p.value("pending").toObject().value("forceAt").toString(), Qt::ISODate), now.addSecs(24 * 3600));
        now = now.addSecs(23 * 3600);
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
        now = now.addSecs(2 * 3600);
        QVERIFY(runUntilIdle(e));
        QTRY_VERIFY_WITH_TIMEOUT(!e.busy(), 30000);
        QCOMPARE(f.installed(e.db()), QString("3.0.0"));
        QVERIFY(!updraft::QtJson::toQt(e.products()).toArray().at(0).toObject().contains("pending"));

        // a recall moves the machine back without asking
        f.forceAfterHours = -1;
        f.setPolicy(4, "1.0.0", {}, {"3.0.0"});
        QVERIFY(runUntilIdle(e));
        QTRY_VERIFY_WITH_TIMEOUT(!e.busy(), 30000);
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
    }

    void approvedForTonightWaitsForTheWindow()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        const auto v1 = f.makePackage("1.0.0", {{"a", "1"}}, &why);
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.installMode = "download-only";
        cfg.maintenanceWindow = *MaintenanceWindow::fromJson(QtJson::fromQt(QJsonDocument::fromJson(kRaw0()).object()), nullptr);
        TestEngine e(cfg);
        std::string err;
        QVERIFY(e.start(&err));
        QDateTime now(QDate(2026, 12, 16), QTime(12, 0));
        e.setClock([&] { return updraft::QtTime::toStd(now); });
        EventSpy events(e);
        QVERIFY(runUntilIdle(e));   // noon, outside the window: downloads and waits anyway (only installing waits for it)
        bool told = true;
        for (const auto &a : events) if (a.at(0).toString() == "approvalNeeded") told = a.at(1).toJsonObject().value("notify").toBool();
        QVERIFY2(!told, "download-only tells nobody");
        QCOMPARE(updraft::QtJson::toQt(e.products()).toArray().at(0).toObject().value("pending").toObject().value("version").toString(), QString("1.0.0"));
        QVERIFY(QFileInfo::exists(f.state + "/cache/acme-app-1.0.0-" + Fixture::host() + ".upkg"));
        QVERIFY(e.approve("acme-app", {}, "window", &err));
        QVERIFY(runUntilIdle(e));   // noon: outside the window
        QVERIFY(f.installed(e.db()).isEmpty());
        QCOMPARE(updraft::QtJson::toQt(e.products()).toArray().at(0).toObject().value("pending").toObject().value("when").toString(), QString("window"));
        now = QDateTime(QDate(2026, 12, 17), QTime(2, 30));
        QVERIFY(runUntilIdle(e));
        QTRY_VERIFY_WITH_TIMEOUT(!e.busy(), 30000);
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
    }

    // ---- pre-download and scheduled installs --------------------------------------------------------------------

    static QJsonObject pendingOf(AgentEngine &e) { return updraft::QtJson::toQt(e.products()).toArray().at(0).toObject().value("pending").toObject(); }
    static QString cachePkg(const Fixture &f, const QString &v) { return f.state + "/cache/acme-app-" + v + "-" + Fixture::host() + ".upkg"; }

    void autoModeDownloadsOutsideTheWindowAndInstallsInIt()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"a", "1"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.maintenanceWindow = *MaintenanceWindow::fromJson(QtJson::fromQt(QJsonDocument::fromJson(kRaw0()).object()), nullptr);
        TestEngine e(cfg);
        std::string err;
        QVERIFY(e.start(&err));
        QDateTime now(QDate(2026, 12, 16), QTime(12, 0));
        e.setClock([&] { return updraft::QtTime::toStd(now); });
        EventSpy events(e);
        QVERIFY(runUntilIdle(e));
        QVERIFY2(QFileInfo::exists(cachePkg(f, "1.0.0")), "downloaded at noon, outside the window");
        QVERIFY(f.installed(e.db()).isEmpty());
        QCOMPARE(pendingOf(e).value("reason").toString(), QString("window"));
        QCOMPARE(QDateTime::fromString(pendingOf(e).value("installAt").toString(), Qt::ISODate), QDateTime(QDate(2026, 12, 17), QTime(2, 0)));
        QCOMPARE(e.db().product("acme-app")->state, QString("ready"));
        bool asked = false, ready = false;
        for (const auto &a : events) { asked |= a.at(0).toString() == "approvalNeeded"; ready |= a.at(0).toString() == "updateReady"; }
        QVERIFY2(!asked && ready, "nobody is asked anything: the update is simply ready");
        now = QDateTime(QDate(2026, 12, 17), QTime(2, 5));
        e.reevaluate();   // what the due timer does
        QTRY_VERIFY_WITH_TIMEOUT(!e.busy() && f.installed(e.db()) == "1.0.0", 30000);
        QVERIFY(pendingOf(e).isEmpty());
    }

    void thePublishersInstallAtIsAFloorForEverybody()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"a", "1"}}, &why));
        f.channelExtra = R"(,"install_at":"2026-12-20T02:00")";   // no offset: this machine's local time
        f.policyFormat = 2;
        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        std::string err;
        QVERIFY(e.start(&err));
        QDateTime now(QDate(2026, 12, 16), QTime(12, 0));
        e.setClock([&] { return updraft::QtTime::toStd(now); });
        QVERIFY(runUntilIdle(e));
        QVERIFY(QFileInfo::exists(cachePkg(f, "1.0.0")));
        QVERIFY(f.installed(e.db()).isEmpty());
        QCOMPARE(pendingOf(e).value("reason").toString(), QString("scheduled"));
        QCOMPARE(QDateTime::fromString(pendingOf(e).value("installAt").toString(), Qt::ISODate), QDateTime(QDate(2026, 12, 20), QTime(2, 0)));
        // a time the user chose that is earlier than the publisher's date does not win
        QVERIFY(e.approve("acme-app", {}, "2026-12-17T03:00", &err));
        QTest::qWait(200);
        QVERIFY(f.installed(e.db()).isEmpty());
        now = QDateTime(QDate(2026, 12, 18), QTime(3, 0));
        e.reevaluate();
        QTest::qWait(200);
        QVERIFY(f.installed(e.db()).isEmpty());
        // the machine slept through the date: it installs on waking, not never
        now = QDateTime(QDate(2026, 12, 24), QTime(9, 0));
        e.reevaluate();
        QTRY_VERIFY_WITH_TIMEOUT(!e.busy() && f.installed(e.db()) == "1.0.0", 30000);
    }

    void aHostGroupScheduleAndTheAdminsSlotGateInstalls()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"a", "1"}}, &why));
        f.productExtra = R"("schedules":{"host-group:lab":{"days":["sat"],"at":"03:00","duration_minutes":60}})";
        f.policyFormat = 2;
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.hostGroups = {"lab"};
        TestEngine e(cfg);
        std::string err;
        QVERIFY(e.start(&err));
        QDateTime now(QDate(2026, 12, 16), QTime(12, 0));   // a Wednesday
        e.setClock([&] { return updraft::QtTime::toStd(now); });
        QVERIFY(runUntilIdle(e));
        QVERIFY(f.installed(e.db()).isEmpty());
        QCOMPARE(pendingOf(e).value("reason").toString(), QString("scheduled"));
        QCOMPARE(QDateTime::fromString(pendingOf(e).value("installAt").toString(), Qt::ISODate), QDateTime(QDate(2026, 12, 19), QTime(3, 0)));
        now = QDateTime(QDate(2026, 12, 19), QTime(3, 20));
        e.reevaluate();
        QTRY_VERIFY_WITH_TIMEOUT(!e.busy() && f.installed(e.db()) == "1.0.0", 30000);

        // the admin's own slot: Sundays 04:00, used instead of a maintenance window
        Fixture g;
        QVERIFY(g.init());
        g.publish("1.0.0", g.makePackage("1.0.0", {{"a", "1"}}, &why));
        g.setPolicy(1, "1.0.0");
        AgentConfig c2 = g.config();
        c2.installSchedule = *InstallSchedule::fromJson(QtJson::fromQt(QJsonObject{{"days", QJsonArray{"sun"}}, {"at", "04:00"}}), nullptr);
        TestEngine e2(c2);
        QVERIFY(e2.start(&err));
        QDateTime now2(QDate(2026, 12, 16), QTime(12, 0));
        e2.setClock([&] { return updraft::QtTime::toStd(now2); });
        QVERIFY(runUntilIdle(e2));
        QVERIFY(g.installed(e2.db()).isEmpty());
        QCOMPARE(QDateTime::fromString(pendingOf(e2).value("installAt").toString(), Qt::ISODate), QDateTime(QDate(2026, 12, 20), QTime(4, 0)));
        now2 = QDateTime(QDate(2026, 12, 20), QTime(4, 10));
        e2.reevaluate();
        QTRY_VERIFY_WITH_TIMEOUT(!e2.busy() && g.installed(e2.db()) == "1.0.0", 30000);
    }

    void aUserChosenTimeInstallsThere()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"a", "1"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.installMode = "ask";
        TestEngine e(cfg);
        std::string err;
        QVERIFY(e.start(&err));
        QDateTime now(QDate(2026, 12, 16), QTime(12, 0));
        e.setClock([&] { return updraft::QtTime::toStd(now); });
        QVERIFY(runUntilIdle(e));
        QCOMPARE(pendingOf(e).value("reason").toString(), QString("approval"));
        QVERIFY(!e.approve("acme-app", {}, "next tuesday", &err));
        QVERIFY(e.approve("acme-app", {}, "2026-12-16T23:30", &err));
        QTest::qWait(200);
        QVERIFY(f.installed(e.db()).isEmpty());
        QCOMPARE(pendingOf(e).value("reason").toString(), QString("scheduled"));
        now = QDateTime(QDate(2026, 12, 16), QTime(23, 31));
        e.reevaluate();
        QTRY_VERIFY_WITH_TIMEOUT(!e.busy() && f.installed(e.db()) == "1.0.0", 30000);
    }

    void theForceClockStartsWhenThePublishersDatePasses()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"a", "1"}}, &why));
        f.forceAfterHours = 1;
        f.channelExtra = R"(,"install_at":"2026-12-20T02:00:00Z")";
        f.policyFormat = 2;
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.installMode = "ask";
        TestEngine e(cfg);
        std::string err;
        QVERIFY(e.start(&err));
        QDateTime now(QDate(2026, 12, 16), QTime(12, 0));
        e.setClock([&] { return updraft::QtTime::toStd(now); });
        QVERIFY(runUntilIdle(e));
        // held since Dec 16, but the hour starts at the publisher's date, not when it was downloaded
        QCOMPARE(QDateTime::fromString(pendingOf(e).value("forceAt").toString(), Qt::ISODate).toUTC(),
                 QDateTime(QDate(2026, 12, 20), QTime(3, 0), QTimeZone::UTC));
        now = QDateTime::fromString("2026-12-20T02:30:00Z", Qt::ISODate);
        e.reevaluate();
        QTest::qWait(300);
        QVERIFY2(f.installed(e.db()).isEmpty(), "the date has passed but not the hour after it");
        now = QDateTime::fromString("2026-12-20T03:30:00Z", Qt::ISODate);
        e.reevaluate();
        QTRY_VERIFY_WITH_TIMEOUT(!e.busy() && f.installed(e.db()) == "1.0.0", 30000);
    }

    void aPreDownloadCannotBeApprovedAsIfItWereAnUpdate()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"a", "1"}}, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", {{"a", "2"}}, &why));
        f.channelExtra = R"(,"next":"2.0.0")";
        f.policyFormat = 2;
        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        std::string err;
        QVERIFY(e.start(&err));
        QVERIFY(runUntilIdle(e));
        QCOMPARE(pendingOf(e).value("reason").toString(), QString("next"));
        QVERIFY(!e.approve("acme-app", {}, "now", &err));
        QVERIFY2(updraft::base::Text::contains(err, "agent install"), err.c_str());
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
    }

    void predownloadFetchesTheTargetBeforeTheRolloutReachesThisMachine()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"a", "1"}}, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", {{"a", "2"}}, &why));
        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        std::string err;
        QVERIFY(e.start(&err));
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
        // 2.0.0 is rolled out to nobody yet, but announced as pre-downloadable
        f.rolloutPct = 0;
        f.channelExtra = R"(,"predownload":true)";
        f.policyFormat = 2;
        f.setPolicy(2, "2.0.0", "1.0.0");
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
        QVERIFY2(QFileInfo::exists(cachePkg(f, "2.0.0")), "downloaded ahead of the rollout");
        QCOMPARE(pendingOf(e).value("version").toString(), QString("2.0.0"));
        QCOMPARE(pendingOf(e).value("reason").toString(), QString("rollout"));
        QVERIFY2(e.db().product("acme-app")->state != "awaiting-approval" && e.db().product("acme-app")->state != "ready", "not an update for this machine yet");
        // the rollout widens: it installs without being asked and without fetching again
        QFile::remove(f.state + "/cache/.marker");
        f.rolloutPct = 100;
        f.setPolicy(3, "2.0.0", "1.0.0");
        QVERIFY(runUntilIdle(e));
        QTRY_VERIFY_WITH_TIMEOUT(!e.busy() && f.installed(e.db()) == "2.0.0", 30000);
        QVERIFY(pendingOf(e).isEmpty());
    }

    void anAnnouncedNextVersionIsFetchedAndHeldWithoutTargetingIt()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"a", "1"}}, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", {{"a", "2"}}, &why));
        f.channelExtra = R"(,"next":"2.0.0")";
        f.policyFormat = 2;
        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        std::string err;
        QVERIFY(e.start(&err));
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
        QVERIFY(QFileInfo::exists(cachePkg(f, "2.0.0")));
        QCOMPARE(pendingOf(e).value("reason").toString(), QString("next"));
        // the day comes: the channel moves to 2.0.0 and it installs from the cache
        f.channelExtra.clear();
        f.policyFormat = 0;
        f.setPolicy(2, "2.0.0", "1.0.0");
        QVERIFY(runUntilIdle(e));
        QTRY_VERIFY_WITH_TIMEOUT(!e.busy() && f.installed(e.db()) == "2.0.0", 30000);
    }

    void aRecallWhileAReleaseIsReadyDropsIt()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"a", "1"}}, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", {{"a", "2"}}, &why));
        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        std::string err;
        QVERIFY(e.start(&err));
        QDateTime now(QDate(2026, 12, 16), QTime(12, 0));
        e.setClock([&] { return updraft::QtTime::toStd(now); });
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
        f.channelExtra = R"(,"install_at":"2026-12-20T02:00")";
        f.policyFormat = 2;
        f.setPolicy(2, "2.0.0", "1.0.0");
        QVERIFY(runUntilIdle(e));
        QCOMPARE(pendingOf(e).value("version").toString(), QString("2.0.0"));
        QCOMPARE(pendingOf(e).value("reason").toString(), QString("scheduled"));
        f.setPolicy(3, "1.0.0", {}, {"2.0.0"});   // 2.0.0 is recalled before its date
        QVERIFY(runUntilIdle(e));
        QVERIFY(pendingOf(e).isEmpty());
        now = QDateTime(QDate(2026, 12, 21), QTime(9, 0));
        e.reevaluate();
        QTest::qWait(300);
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
    }

    void aPolicyFromANewerFormatIsRefusedAndTheOldOneKeepsWorking()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        f.publish("1.0.0", f.makePackage("1.0.0", {{"a", "1"}}, &why));
        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        std::string err;
        QVERIFY(e.start(&err));
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
        f.publish("2.0.0", f.makePackage("2.0.0", {{"a", "2"}}, &why));
        f.policyFormat = 9;
        f.setPolicy(2, "2.0.0", "1.0.0");
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
    }

    void maintenanceWindowAndMeteredDeferAutomaticWorkOnly()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        const auto v1 = f.makePackage("1.0.0", {{"a", "1"}}, &why);
        const auto v2 = f.makePackage("2.0.0", {{"a", "2"}}, &why);
        f.publish("1.0.0", v1);
        f.publish("2.0.0", v2);
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.maintenanceWindow = *MaintenanceWindow::fromJson(QtJson::fromQt(QJsonDocument::fromJson(kRaw0()).object()), nullptr);
        TestEngine e(cfg);
        std::string err;
        QVERIFY(e.start(&err));
        QDateTime now(QDate(2026, 12, 16), QTime(12, 0));
        e.setClock([&] { return updraft::QtTime::toStd(now); });
        bool metered = false;
        e.setMeteredProbe([&] { return metered; });

        QVERIFY(runUntilIdle(e));   // noon: outside the window
        QVERIFY2(f.installed(e.db()).isEmpty(), "automatic install must wait for the window");
        QCOMPARE(updraft::QtJson::toQt(e.status()).toObject().value("deferred").toString(), QStringLiteral("outside the maintenance window"));
        QVERIFY(!updraft::QtJson::toQt(e.products()).toArray().at(0).toObject().value("target").toString().isEmpty());   // the GUI still sees what is pending

        // a manual request is never deferred
        QVERIFY(e.install("acme-app", "1.0.0", &err));
        QTRY_VERIFY_WITH_TIMEOUT(!e.busy(), 30000);
        QCOMPARE(f.installed(e.db()), QStringLiteral("1.0.0"));

        // 03:00 but on a metered link: still held
        f.setPolicy(2, "2.0.0");
        now = QDateTime(QDate(2026, 12, 16), QTime(3, 0));
        metered = true;
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QStringLiteral("1.0.0"));
        QCOMPARE(updraft::QtJson::toQt(e.status()).toObject().value("deferred").toString(), QStringLiteral("metered connection"));

        metered = false;
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QStringLiteral("2.0.0"));
    }

    void windowAndProxyParsing()
    {
        std::string err;
        const auto w = *MaintenanceWindow::fromJson(QtJson::fromQt(QJsonDocument::fromJson(kRaw1()).object()), nullptr);
        auto at = [](int y, int m, int d, int h, int mi) { return QtTime::toStd(QDateTime(QDate(y, m, d), QTime(h, mi))); };
        QVERIFY(w.contains(at(2026, 12, 19, 23, 0)));    // Saturday 23:00
        QVERIFY(w.contains(at(2026, 12, 20, 3, 59)));    // ...still the Saturday-night window on Sunday morning
        QVERIFY(!w.contains(at(2026, 12, 20, 4, 0)));
        QVERIFY(!w.contains(at(2026, 12, 20, 23, 0)));   // Sunday night: not a listed day
        QVERIFY(!w.contains(at(2026, 12, 19, 12, 0)));
        QVERIFY(MaintenanceWindow{}.contains(at(2026, 1, 1, 0, 0)));   // no window configured = always
        QVERIFY(!MaintenanceWindow::fromJson(QtJson::fromQt(QJsonDocument::fromJson(kRaw2()).object()), nullptr));
        QVERIFY(!MaintenanceWindow::fromJson(QtJson::fromQt(QJsonDocument::fromJson(kRaw3()).object()), nullptr));

        std::string perr;
        const auto http = ProxySpec::parse("http://us%40er:p%3Aw@Proxy.Corp:8080", &perr);
        QVERIFY(http && http->type == ProxySpec::Type::Http && http->port == 8080 && http->user == "us@er" && http->password == "p:w" && http->host == "proxy.corp");
        QVERIFY(ProxySpec::parse("socks5://10.0.0.1", &perr)->port == 1080 && ProxySpec::parse("https://p", &perr)->port == 443);
        QVERIFY(!ProxySpec::parse("ftp://x", &perr) && !ProxySpec::parse("nonsense", &perr));
        const auto cfg = AgentConfig::fromJson(kRaw4(), &err);
        QVERIFY2(cfg, err.c_str());
        QCOMPARE(cfg->maxBytesPerSec, std::int64_t(524288));
        QVERIFY(!cfg->deferOnMetered && cfg->proxy && cfg->maintenanceWindow.enabled);
        QVERIFY(!AgentConfig::fromJson(kRaw5(), &err));
    }

    void configParsingIsStrict()
    {
        std::string err;
        QVERIFY(!AgentConfig::fromJson("{", &err));
        QVERIFY(!AgentConfig::fromJson(cfgNoKey(), &err));   // no public key: never run unsigned
        QVERIFY(base::Text::contains(err, "public_key"));
        QVERIFY(!AgentConfig::fromJson(cfgInsecureApi(), &err));
        const auto ok = AgentConfig::fromJson(cfgGood(), &err);
        QVERIFY2(ok, err.c_str());
        QCOMPARE(ok->products.at(0).healthCheck, (std::vector<std::string>{"x", "y"}));
        QVERIFY(!AgentConfig::fromJson(cfgBadProduct(), &err));
        QCOMPARE(ok->installMode, std::string("auto"));
        const auto ask = AgentConfig::fromJson(R"({"policy_repo":"a/b","public_key":"k","install_mode":"ask","products":[{"name":"p","repo":"o/r","install_mode":"download-only"}]})", &err);
        QVERIFY2(ask, err.c_str());
        QCOMPARE(ask->installMode, std::string("ask"));
        QCOMPARE(ask->products.at(0).installMode, std::string("download-only"));
        QVERIFY(!AgentConfig::fromJson(R"({"policy_repo":"a/b","public_key":"k","install_mode":"sometimes"})", &err));
        QVERIFY(base::Text::contains(err, "install_mode"));
        QVERIFY(!AgentConfig::fromJson(R"({"policy_repo":"a/b","public_key":"k","products":[{"name":"p","repo":"o/r","install_mode":"later"}]})", &err));
    }
};

QTEST_GUILESS_MAIN(TstAgent)
#include "tst_agent.moc"
