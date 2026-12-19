// Vendor installers: the runner (exit codes, timeout, cancel, no shell, hash re-check) and the agent's gates
// (off by default, product and host allow-lists, no credentials to the vendor, failure is reported as a failure).
#include "AgentFixture.h"
#include "updraft/core/QtText.h"
#include "updraft/agent/ExternalInstaller.h"
#include "updraft/base/Text.h"

#include <QProcessEnvironment>
#include <algorithm>

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QThread>
#include <thread>

using updraft::base::Text;
using updraft::test::u8;

namespace {

QString writeScript(const QString &path, const QString &body)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return {};
    f.write(("#!/bin/sh\n" + body + "\n").toUtf8());
    f.close();
    QFile::setPermissions(path, QFile::permissions(path) | QFileDevice::ExeOwner);
    return path;
}

InstallerSpec customSpec(const QStringList &args = {})
{
    InstallerSpec s;
    s.type = InstallerSpec::Type::Custom;
    for (const QString &a : args) s.args.push_back(a.toStdString());
    s.rebootCodes = {7};
    return s;
}

struct Script {
    QString path, sha;
    qint64 size = 0;
};

Script makeScript(const QString &dir, const QString &name, const QString &body)
{
    Script s;
    s.path = writeScript(dir + "/" + name, body);
    const QByteArray bytes = updraft::test::readAll(s.path);
    s.sha = crypto::sha256Hex(bytes);
    s.size = bytes.size();
    return s;
}

// The manifest for a vendor installer served as a hosted asset or pinned to `url`.
QByteArray externalManifest(const QString &version, const Script &s, const QString &url, const QString &asset)
{
    QJsonObject inst{{"type", "custom"}, {"args", QJsonArray{"--go"}}};
    QJsonObject art{{"platform", Fixture::host()}, {"size", double(s.size)}, {"sha256", s.sha}, {"installer", inst}};
    if (url.isEmpty()) art["asset"] = asset;
    else art["url"] = url;
    QJsonObject m{{"product", "acme-app"}, {"version", version}, {"released", "2026-12-01T10:00:00Z"}, {"artifacts", QJsonArray{art}}};
    return QJsonDocument(m).toJson(QJsonDocument::Compact);
}

} // namespace

class TstExternal : public QObject {
    Q_OBJECT
private slots:
    void exitCodesDecideTheOutcome()
    {
#ifdef Q_OS_WIN
        QSKIP("shell-script installers");
#endif
        QTemporaryDir d;
        const std::atomic<bool> noCancel{false};
        ExternalInstaller::Host host;
        host.cancel = &noCancel;
        const Script ok = makeScript(d.path(), "ok.sh", "exit 0");
        QVERIFY(ExternalInstaller::run(customSpec(), u8(ok.path), u8(ok.sha), ok.size, "macos", host).ok);
        const Script reboot = makeScript(d.path(), "reboot.sh", "exit 7");
        const auto rr = ExternalInstaller::run(customSpec(), u8(reboot.path), u8(reboot.sha), reboot.size, "macos", host);
        QVERIFY(rr.ok && rr.rebootRequired);
        const Script bad = makeScript(d.path(), "bad.sh", "echo boom; exit 1");
        const auto br = ExternalInstaller::run(customSpec(), u8(bad.path), u8(bad.sha), bad.size, "macos", host);
        QVERIFY(!br.ok);
        QVERIFY2(Text::contains(br.error, "code 1") && Text::contains(br.error, "boom"), br.error.c_str());
    }

    void aChangedFileNeverRuns()
    {
#ifdef Q_OS_WIN
        QSKIP("shell-script installers");
#endif
        QTemporaryDir d;
        const Script s = makeScript(d.path(), "i.sh", "touch " + d.path() + "/ran");
        QFile f(s.path);
        QVERIFY(f.open(QIODevice::Append));
        f.write("# tampered\n");
        f.close();
        const auto r = ExternalInstaller::run(customSpec(), u8(s.path), u8(s.sha), s.size, "macos", {});
        QVERIFY(!r.ok);
        QVERIFY(Text::contains(r.error, "no longer matches"));
        QVERIFY(!QFile::exists(d.path() + "/ran"));
    }

    void argumentsAreNotParsedByAShell()
    {
#ifdef Q_OS_WIN
        QSKIP("shell-script installers");
#endif
        QTemporaryDir d;
        const QString marker = d.path() + "/pwned";
        const Script s = makeScript(d.path(), "i.sh", "test \"$1\" = '$(touch " + marker + ");`id`;x' || exit 3");
        const auto r = ExternalInstaller::run(customSpec({"$(touch " + marker + ");`id`;x"}), u8(s.path), u8(s.sha), s.size, "macos", {});
        QVERIFY2(r.ok, r.error.c_str());
        QVERIFY(!QFile::exists(marker));
    }

    void fileAndRootPlaceholdersAreExpanded()
    {
        InstallerSpec s;
        s.type = InstallerSpec::Type::Qtifw;
        s.root = "/opt/qt";
        std::string why;
        const auto c = ExternalInstaller::command(s, "/c/qt.run", "linux", &why);
        QVERIFY2(c, why.c_str());
        QCOMPARE(c->program, std::string("/c/qt.run"));
        const auto has = [&](const char *a) { return std::find(c->args.begin(), c->args.end(), a) != c->args.end(); };
        QVERIFY(has("--accept-licenses") && has("--accept-obligations"));
        QVERIFY(c->args.size() >= 2);
        QCOMPARE(std::vector<std::string>(c->args.end() - 2, c->args.end()), std::vector<std::string>({"--root", "/opt/qt"}));
        InstallerSpec msi;
        msi.type = InstallerSpec::Type::Msi;
        QVERIFY(!ExternalInstaller::command(msi, "/x.msi", "macos", &why));
        QVERIFY(Text::contains(why, "windows"));
    }

    void aSlowInstallerIsStopped()
    {
#ifdef Q_OS_WIN
        QSKIP("shell-script installers");
#endif
        QTemporaryDir d;
        const Script s = makeScript(d.path(), "slow.sh", "sleep 30");
        std::atomic<bool> cancel{false};
        ExternalInstaller::Host host;
        host.cancel = &cancel;
        std::thread t([&] { QThread::msleep(400); cancel = true; });
        const auto r = ExternalInstaller::run(customSpec(), u8(s.path), u8(s.sha), s.size, "macos", host);
        t.join();
        QVERIFY(!r.ok);
        QVERIFY2(Text::contains(r.error, "cancelled"), r.error.c_str());
    }

    void anUncheckableSignerIsARefusal()
    {
#ifdef Q_OS_WIN
        QSKIP("shell-script installers");
#endif
        QTemporaryDir d;
        const Script s = makeScript(d.path(), "i.sh", "touch " + d.path() + "/ran");
        InstallerSpec spec = customSpec();
        spec.signer = InstallerSpec::Signer{"The Vendor", "ABCDE12345"};
        for (const char *os : {"linux", "windows", "macos"}) {   // macOS can check, but this script is not signed
            const auto r = ExternalInstaller::run(spec, u8(s.path), u8(s.sha), s.size, os, {});
            QVERIFY2(!r.ok, os);
        }
        QVERIFY(!QFile::exists(d.path() + "/ran"));
        QCOMPARE(ExternalInstaller::teamIdFrom("Authority=Developer ID Application: Qt Group (L8SZTZ6M2P)\nTeamIdentifier=L8SZTZ6M2P"), std::string("L8SZTZ6M2P"));
        QCOMPARE(ExternalInstaller::teamIdFrom("   1. Developer ID Installer: The Vendor (ABCDE12345)"), std::string("ABCDE12345"));
        QVERIFY(ExternalInstaller::teamIdFrom("nothing here").empty());
    }

    void environmentIsScrubbed()
    {
        qputenv("DYLD_INSERT_LIBRARIES", "/tmp/evil.dylib");
        qputenv("LD_PRELOAD", "/tmp/evil.so");
        const base::Environment env = ExternalInstaller::cleanEnvironment("macos");
        QVERIFY(!env.contains("DYLD_INSERT_LIBRARIES") && !env.contains("LD_PRELOAD"));
        QVERIFY(env.contains("PATH"));
        qunsetenv("DYLD_INSERT_LIBRARIES");
        qunsetenv("LD_PRELOAD");
    }

    // The environment for each OS is exactly what the Qt runner built (its rules restated here over Qt's own view of
    // the environment), with variables of every kind set: kept, dropped, Windows-only and steering ones.
    void environmentMatchesTheQtRules()
    {
        const std::vector<std::pair<const char *, const char *>> vars = {{"SystemRoot", "C:\\Windows"}, {"windir", "W"}, {"ProgramData", "PD"},
            {"ProgramFiles(x86)", "PF86"}, {"TEMP", "T"}, {"LC_ALL", "de_DE.UTF-8"}, {"TMPDIR", "/tmp/x"}, {"LANG", ""}, {"LD_PRELOAD", "e"},
            {"DYLD_FOO", "e"}, {"http_proxy", "http://u:p@proxy"}};
        for (const auto &[k, v] : vars) qputenv(k, v);
        const QProcessEnvironment sys = QProcessEnvironment::systemEnvironment();
        for (const char *os : {"macos", "linux", "windows"}) {
            const bool win = QByteArray(os) == "windows";
            const QStringList keep = win ? QStringList{"SystemRoot", "windir", "ProgramData", "ProgramFiles", "ProgramFiles(x86)", "ProgramW6432", "TEMP", "TMP", "ComSpec", "USERPROFILE", "APPDATA", "LOCALAPPDATA"}
                                         : QStringList{"HOME", "LANG", "LC_ALL", "TMPDIR", "USER", "LOGNAME"};
            QProcessEnvironment ref;
            for (const QString &k : keep) if (sys.contains(k)) ref.insert(k, sys.value(k));
            ref.insert("PATH", win ? sys.value("SystemRoot") + "\\System32;" + sys.value("SystemRoot") : QStringLiteral("/usr/bin:/bin:/usr/sbin:/sbin"));
            QStringList want = ref.toStringList();
            want.sort();
            QStringList got;
            for (const std::string &e : ExternalInstaller::cleanEnvironment(os).entries()) got << QString::fromStdString(e);
            got.sort();
            QCOMPARE(got, want);
        }
        for (const auto &[k, v] : vars) qunsetenv(k);
    }

    // The child really gets that environment and nothing else.
    void theInstallerSeesOnlyTheCleanEnvironment()
    {
#ifdef Q_OS_WIN
        QSKIP("POSIX env");
#endif
        qputenv("LD_PRELOAD", "e");
        std::vector<std::string> lines;
        ExternalInstaller::Host host;
        host.line = [&](const std::string &l) { lines.push_back(l); };
        InstallerSpec spec = customSpec();
        const auto r = ExternalInstaller::execute({"/usr/bin/env", {}}, spec, "macos", host);
        qunsetenv("LD_PRELOAD");
        QVERIFY2(r.ok, r.error.c_str());
        std::sort(lines.begin(), lines.end());
        QCOMPARE(lines, ExternalInstaller::cleanEnvironment("macos").entries());
    }

    void anAgentRefusesUntilTheOwnerOptsIn()
    {
#ifdef Q_OS_WIN
        QSKIP("shell-script installers");
#endif
        Fixture f;
        QVERIFY(f.init());
        const Script s = makeScript(f.root, "setup.sh", "touch " + f.root + "/ran; exit 0");
        const QByteArray m = externalManifest("1.0.0", s, {}, "setup.sh");
        f.gh.addAsset("acme", "app", "v1.0.0", "setup.sh", updraft::test::readAll(s.path));
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json", m);
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json.sig", QtBytes::fromStd(SignedDocument::sign(QtBytes::view(m), QtBytes::view(f.keys.secretKey))));
        f.setPolicy(1, "1.0.0");

        AgentConfig c = f.config();
        {   // default: off
            AgentEngine e(c);
            { std::string err; QVERIFY2(e.start(&err), err.c_str()); }
            QVERIFY(runUntilIdle(e));
            QVERIFY(f.installed(e.db()).isEmpty());
            QVERIFY(!QFile::exists(f.root + "/ran"));
        }
        {   // enabled but the product is not named
            c.externalInstallers.enabled = true;
            AgentEngine e(c);
            { std::string err; QVERIFY2(e.start(&err), err.c_str()); }
            QVERIFY(runUntilIdle(e));
            QVERIFY(!QFile::exists(f.root + "/ran"));
        }
        c.externalInstallers.products = {"acme-app"};
        AgentEngine e(c);
        { std::string err; QVERIFY2(e.start(&err), err.c_str()); }
        QVERIFY(runUntilIdle(e));
        QTRY_VERIFY(QFile::exists(f.root + "/ran"));
        QTRY_COMPARE(f.installed(e.db()), QString("1.0.0"));
    }

    void aPinnedDownloadStaysOnItsHostAndSendsNoCredentials()
    {
#ifdef Q_OS_WIN
        QSKIP("shell-script installers");
#endif
        Fixture f;
        QVERIFY(f.init());
        const Script s = makeScript(f.root + "/", "vendor.sh", "exit 0");
        QDir().mkpath(f.root + "/vendor");
        QVERIFY(QFile::copy(s.path, f.root + "/vendor/vendor.sh"));
        test::StaticHost vendor(f.root + "/vendor");
        QVERIFY(vendor.start());
        const QString url = vendor.baseUrl().toString() + "vendor.sh";
        const QByteArray m = externalManifest("1.0.0", s, url, {});
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json", m);
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json.sig", QtBytes::fromStd(SignedDocument::sign(QtBytes::view(m), QtBytes::view(f.keys.secretKey))));
        f.setPolicy(1, "1.0.0");

        AgentConfig c = f.config();
        c.externalInstallers = {true, {"acme-app"}, {}, {}};
        {   // the host is not allowed
            AgentEngine e(c);
            { std::string err; QVERIFY2(e.start(&err), err.c_str()); }
            QVERIFY(runUntilIdle(e));
            QVERIFY(vendor.requests.isEmpty());
        }
        c.externalInstallers.hosts = {"127.0.0.1"};
        AgentEngine e(c);
        { std::string err; QVERIFY2(e.start(&err), err.c_str()); }
        QVERIFY(runUntilIdle(e));
        QTRY_COMPARE(f.installed(e.db()), QString("1.0.0"));
        QVERIFY(!vendor.requests.isEmpty());
        for (const auto &r : vendor.requests) QVERIFY2(!r.headers.contains("authorization"), "the update source's credentials must never reach the vendor");
    }

    void aLicenceMustBeAcceptedByTheOwner()
    {
#ifdef Q_OS_WIN
        QSKIP("shell-script installers");
#endif
        Fixture f;
        QVERIFY(f.init());
        const Script s = makeScript(f.root, "setup.sh", "touch " + f.root + "/ran");
        QJsonObject o = QJsonDocument::fromJson(externalManifest("1.0.0", s, {}, "setup.sh")).object();
        QJsonArray arts = o["artifacts"].toArray();
        QJsonObject art = arts[0].toObject(), inst = art["installer"].toObject();
        inst["license"] = QJsonObject{{"name", "LGPL-3.0"}, {"text_url", "https://example.org/lgpl.txt"}, {"sha256", QString(64, 'a')}};
        art["installer"] = inst;
        o["artifacts"] = QJsonArray{art};
        const QByteArray m = QJsonDocument(o).toJson(QJsonDocument::Compact);
        f.gh.addAsset("acme", "app", "v1.0.0", "setup.sh", updraft::test::readAll(s.path));
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json", m);
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json.sig", QtBytes::fromStd(SignedDocument::sign(QtBytes::view(m), QtBytes::view(f.keys.secretKey))));
        f.setPolicy(1, "1.0.0");
        AgentConfig c = f.config();
        c.externalInstallers = {true, {"acme-app"}, {}, {}};
        {
            AgentEngine e(c);
            { std::string err; QVERIFY2(e.start(&err), err.c_str()); }
            QVERIFY(runUntilIdle(e));
            QVERIFY(!QFile::exists(f.root + "/ran"));
        }
        {   // a signed command that accepts the licence is enough, and only for that licence
            AgentEngine e(c);
            { std::string err; QVERIFY2(e.start(&err), err.c_str()); }
            e.acceptLicense("acme-app", "GPL-2.0");
            QVERIFY(runUntilIdle(e));
            QVERIFY(!QFile::exists(f.root + "/ran"));
            e.acceptLicense("acme-app", "LGPL-3.0");
            std::string ierr;
            QVERIFY2(e.install("acme-app", "1.0.0", &ierr), ierr.c_str());   // what a signed install command does
            QTRY_VERIFY(QFile::exists(f.root + "/ran"));
            QFile::remove(f.root + "/ran");
        }
        c.externalInstallers.licenses = {"LGPL-3.0"};
        c.stateDir = (f.root + "/state2").toStdString();   // a machine that has not installed it yet
        AgentEngine e(c);
        { std::string err; QVERIFY2(e.start(&err), err.c_str()); }
        QVERIFY(runUntilIdle(e));
        QTRY_VERIFY(QFile::exists(f.root + "/ran"));
    }

    void anAttendedInstallerIsHeldUntilTheUserStartsIt()
    {
#ifdef Q_OS_WIN
        QSKIP("shell-script installers");
#endif
        Fixture f;
        QVERIFY(f.init());
        const Script s = makeScript(f.root, "setup.sh", "touch " + f.root + "/ran");
        QJsonObject o = QJsonDocument::fromJson(externalManifest("1.0.0", s, {}, "setup.sh")).object();
        QJsonObject art = o["artifacts"].toArray()[0].toObject(), inst = art["installer"].toObject();
        inst["attended"] = true;
        art["installer"] = inst;
        o["artifacts"] = QJsonArray{art};
        const QByteArray m = QJsonDocument(o).toJson(QJsonDocument::Compact);
        f.gh.addAsset("acme", "app", "v1.0.0", "setup.sh", updraft::test::readAll(s.path));
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json", m);
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json.sig", QtBytes::fromStd(SignedDocument::sign(QtBytes::view(m), QtBytes::view(f.keys.secretKey))));
        f.setPolicy(1, "1.0.0");
        AgentConfig c = f.config();
        c.externalInstallers = {true, {"acme-app"}, {}, {}};
        AgentEngine e(c);
        { std::string err; QVERIFY2(e.start(&err), err.c_str()); }
        EventSpy ev(e);
        QVERIFY(runUntilIdle(e));
        QVERIFY(!QFile::exists(f.root + "/ran"));
        QVERIFY(f.installed(e.db()).isEmpty());
        QVERIFY(runUntilIdle(e));   // a later check neither re-downloads nor announces it again
        int ready = 0;
        for (const auto &a : ev) ready += a.at(0).toString() == "updateReady";
        QCOMPARE(ready, 1);
        std::string err;
        QVERIFY(!e.launchInstaller("acme-app", "9.9.9", &err));
        QVERIFY2(e.launchInstaller("acme-app", "1.0.0", &err), err.c_str());
        QTRY_VERIFY(QFile::exists(f.root + "/ran"));
        QVERIFY2(f.installed(e.db()).isEmpty(), "Updraft cannot see how a vendor GUI ends, so it must not record an install");
    }

    void aSystemAgentNeverStartsAWindow()
    {
#ifdef Q_OS_WIN
        QSKIP("shell-script installers");
#endif
        Fixture f;
        QVERIFY(f.init());
        AgentConfig c = f.config();
        c.scope = Scope::System;
        AgentEngine e(c);
        { std::string err; QVERIFY2(e.start(&err), err.c_str()); }
        std::string err;
        QVERIFY(!e.launchInstaller("acme-app", {}, &err));
    }

    void aVendorInstallRollsBackByUninstallingThenReinstalling()
    {
#ifdef Q_OS_WIN
        QSKIP("shell-script installers");
#endif
        Fixture f;
        QVERIFY(f.init());
        const QString log = f.root + "/log";
        const Script un = makeScript(f.root, "uninstall.sh", "echo uninstall >> " + log);
        for (const QString v : {"1.0.0", "2.0.0"}) {
            const Script s = makeScript(f.root, "setup-" + v + ".sh", "echo install-" + v + " >> " + log);
            QJsonObject o = QJsonDocument::fromJson(externalManifest(v, s, {}, "setup-" + v + ".sh")).object();
            QJsonObject art = o["artifacts"].toArray()[0].toObject(), inst = art["installer"].toObject();
            inst["uninstall"] = QJsonObject{{"program", un.path}};
            art["installer"] = inst;
            o["artifacts"] = QJsonArray{art};
            const QByteArray m = QJsonDocument(o).toJson(QJsonDocument::Compact);
            f.gh.addAsset("acme", "app", "v" + v, "setup-" + v + ".sh", updraft::test::readAll(s.path));
            f.gh.addAsset("acme", "app", "v" + v, "manifest.json", m);
            f.gh.addAsset("acme", "app", "v" + v, "manifest.json.sig", QtBytes::fromStd(SignedDocument::sign(QtBytes::view(m), QtBytes::view(f.keys.secretKey))));
        }
        AgentConfig c = f.config();
        c.externalInstallers = {true, {"acme-app"}, {}, {}};
        AgentEngine e(c);
        { std::string err; QVERIFY2(e.start(&err), err.c_str()); }
        f.setPolicy(1, "1.0.0");
        QVERIFY(runUntilIdle(e));
        f.setPolicy(2, "2.0.0");
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QString("2.0.0"));
        std::string err;
        QVERIFY2(e.rollback("acme-app", {}, &err), err.c_str());
        QTRY_COMPARE_WITH_TIMEOUT(f.installed(e.db()), QString("1.0.0"), 20000);
        QCOMPARE(updraft::test::readAll(log), QByteArray("install-1.0.0\ninstall-2.0.0\nuninstall\ninstall-1.0.0\n"));
    }

    void aVendorInstallWithoutAnUninstallCannotBeRolledBack()
    {
#ifdef Q_OS_WIN
        QSKIP("shell-script installers");
#endif
        Fixture f;
        QVERIFY(f.init());
        for (const QString v : {"1.0.0", "2.0.0"}) {
            const Script s = makeScript(f.root, "setup-" + v + ".sh", "exit 0");
            const QByteArray m = externalManifest(v, s, {}, "setup-" + v + ".sh");
            f.gh.addAsset("acme", "app", "v" + v, "setup-" + v + ".sh", updraft::test::readAll(s.path));
            f.gh.addAsset("acme", "app", "v" + v, "manifest.json", m);
            f.gh.addAsset("acme", "app", "v" + v, "manifest.json.sig", QtBytes::fromStd(SignedDocument::sign(QtBytes::view(m), QtBytes::view(f.keys.secretKey))));
        }
        AgentConfig c = f.config();
        c.externalInstallers = {true, {"acme-app"}, {}, {}};
        AgentEngine e(c);
        { std::string err; QVERIFY2(e.start(&err), err.c_str()); }
        f.setPolicy(1, "1.0.0");
        QVERIFY(runUntilIdle(e));
        f.setPolicy(2, "2.0.0");
        QVERIFY(runUntilIdle(e));
        std::string err;
        QVERIFY(!e.rollback("acme-app", {}, &err));
        QVERIFY2(updraft::base::Text::contains(err, "no way to uninstall"), err.c_str());
        QCOMPARE(f.installed(e.db()), QString("2.0.0"));
    }

    void aFailedUninstallLeavesTheInstalledVersionAlone()
    {
#ifdef Q_OS_WIN
        QSKIP("shell-script installers");
#endif
        Fixture f;
        QVERIFY(f.init());
        const QString log = f.root + "/log";
        const Script un = makeScript(f.root, "uninstall.sh", "exit 9");
        for (const QString v : {"1.0.0", "2.0.0"}) {
            const Script s = makeScript(f.root, "setup-" + v + ".sh", "echo install-" + v + " >> " + log);
            QJsonObject o = QJsonDocument::fromJson(externalManifest(v, s, {}, "setup-" + v + ".sh")).object();
            QJsonObject art = o["artifacts"].toArray()[0].toObject(), inst = art["installer"].toObject();
            inst["uninstall"] = QJsonObject{{"program", un.path}};
            art["installer"] = inst;
            o["artifacts"] = QJsonArray{art};
            const QByteArray m = QJsonDocument(o).toJson(QJsonDocument::Compact);
            f.gh.addAsset("acme", "app", "v" + v, "setup-" + v + ".sh", updraft::test::readAll(s.path));
            f.gh.addAsset("acme", "app", "v" + v, "manifest.json", m);
            f.gh.addAsset("acme", "app", "v" + v, "manifest.json.sig", QtBytes::fromStd(SignedDocument::sign(QtBytes::view(m), QtBytes::view(f.keys.secretKey))));
        }
        AgentConfig c = f.config();
        c.externalInstallers = {true, {"acme-app"}, {}, {}};
        AgentEngine e(c);
        { std::string err; QVERIFY2(e.start(&err), err.c_str()); }
        f.setPolicy(1, "1.0.0");
        QVERIFY(runUntilIdle(e));
        f.setPolicy(2, "2.0.0");
        QVERIFY(runUntilIdle(e));
        std::string err;
        QVERIFY2(e.rollback("acme-app", {}, &err), err.c_str());
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QString("2.0.0"));
        QCOMPARE(updraft::test::readAll(log), QByteArray("install-1.0.0\ninstall-2.0.0\n"));   // the old installer never ran over a half-removed one
    }

    void aFailingInstallerIsReportedAsFailed()
    {
#ifdef Q_OS_WIN
        QSKIP("shell-script installers");
#endif
        Fixture f;
        QVERIFY(f.init());
        const Script s = makeScript(f.root, "setup.sh", "exit 5");
        const QByteArray m = externalManifest("1.0.0", s, {}, "setup.sh");
        f.gh.addAsset("acme", "app", "v1.0.0", "setup.sh", updraft::test::readAll(s.path));
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json", m);
        f.gh.addAsset("acme", "app", "v1.0.0", "manifest.json.sig", QtBytes::fromStd(SignedDocument::sign(QtBytes::view(m), QtBytes::view(f.keys.secretKey))));
        f.setPolicy(1, "1.0.0");
        AgentConfig c = f.config();
        c.externalInstallers = {true, {"acme-app"}, {}, {}};
        AgentEngine e(c);
        { std::string err; QVERIFY2(e.start(&err), err.c_str()); }
        QVERIFY(runUntilIdle(e));
        QVERIFY(f.installed(e.db()).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TstExternal)
#include "tst_external.moc"
