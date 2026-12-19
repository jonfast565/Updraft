// M6: the publisher side. Unit tests for the policy editor / manifest builder, then the full control-plane loop through
// the real updraftctl binary against the fake GitHub: keygen -> release create -> policy promote (staged) -> agent
// installs -> rollout 100 -> recall -> agent rolls back. Everything the agent consumes was produced by the CLI.
#include "../agent/AgentFixture.h"
#include "../support/FakeGitHub.h"
#include "HttpSync.h"

#include <atomic>
#include <functional>
#include <thread>
#include "updraft/core/QtText.h"
#include "updraft/core/QtJson.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/model/Policy.h"
#include "updraft/publish/ManifestBuilder.h"
#include "updraft/publish/PolicyEditor.h"

#include <QCryptographicHash>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTest>

using namespace updraft;

// Manifest parsing with the Qt error type these tests compare against.
static std::optional<Manifest> parseM(std::string_view json, QString *err = nullptr)
{
    std::string why;
    auto m = Manifest::fromJson(json, &why);
    if (err) *err = QString::fromStdString(why);
    return m;
}
using namespace updraft::publish;

namespace {
struct CtlResult { int code = -1; QString out, err; };

// The fake server lives in this process, so the CLI runs on a worker while our event loop keeps serving.
// It starts through posix_spawn (base::Process), not QProcess's fork(): under ASan on macOS a fork() child can
// inherit the sanitizer's allocation lock held by another thread and abort before it gets to exec.
// stdout and stderr arrive together, in both fields.
CtlResult runCtl(const QStringList &args, const QProcessEnvironment &env)
{
    std::vector<std::string> argv{"-i"};
    for (const QString &kv : env.toStringList()) argv.push_back(kv.toStdString());
    argv.push_back(UPDRAFTCTL_EXE);
    for (const QString &a : args) argv.push_back(a.toStdString());
    updraft::base::Process::Options o;
    o.timeoutMs = 60000;
    updraft::base::Process::Outcome r;
    std::atomic<bool> done = false;
    std::thread worker([&] { r = updraft::base::Process::run("/usr/bin/env", argv, o); done = true; });
    while (!done) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    worker.join();
    const QString text = QString::fromStdString(r.output + r.error);
    return {r.crashed || !r.started ? -1 : r.exitCode, text, text};
}

Policy parsePolicy(std::string_view json)
{
    std::string why;
    const auto p = Policy::fromJson(json, &why);
    if (!p) qFatal("policy invalid: %s", why.c_str());
    return *p;
}
} // namespace

class TstPublish : public QObject {
    Q_OBJECT
    // HttpSync blocks on its own loop; the fake servers answer from this thread's Qt events, so the call runs aside.
    static HttpSync::Reply served(const std::function<HttpSync::Reply()> &call)
    {
        HttpSync::Reply reply;
        std::atomic<bool> done = false;
        std::thread worker([&] { reply = call(); done = true; });
        while (!done) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        worker.join();
        return reply;
    }

private slots:
    void vendorInstallersAreDescribedHashedAndSigned()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const crypto::KeyPair kp = crypto::generateKeyPair();
        QFile key(dir.filePath("k.key"));
        QVERIFY(key.open(QIODevice::WriteOnly));
        key.write(crypto::toBase64(kp.secretKey).toUtf8());
        key.close();
        const QByteArray bytes = "#!/bin/sh\nexit 0\n";
        QFile inst(dir.filePath("setup-linux.run"));
        QVERIFY(inst.open(QIODevice::WriteOnly));
        inst.write(bytes);
        inst.close();
        const QProcessEnvironment env;

        auto r = runCtl({"external", "add", dir.filePath("setup-linux.run"), "--platform", "linux-x64", "--type", "custom", "--arg", "--quiet", "--timeout-min", "30", "-o", dir.filePath("a.json")}, env);
        QVERIFY2(r.code == 0, qPrintable(r.err));
        r = runCtl({"external", "add", "--url", "https://download.example.org/qt-online-installer.exe", "--platform", "windows-x64", "--type", "qtifw",
                    "--sha256", QString(64, 'a'), "--size", "4096", "--license-name", "LGPL-3.0", "--license-url", "https://www.gnu.org/licenses/lgpl-3.0.txt", "-o", dir.filePath("b.json")}, env);
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QVERIFY(runCtl({"external", "add", dir.filePath("setup-linux.run"), "--platform", "linux-x64", "-o", dir.filePath("c.json")}, env).code != 0);   // cannot tell the type: asks for --type
        QVERIFY(runCtl({"external", "add", "--url", "http://plain.example/x.exe", "--platform", "windows-x64", "--type", "nsis", "--sha256", QString(64, 'b'), "--size", "1", "-o", dir.filePath("d.json")}, env).code == 0);   // the spec itself is fine...

        r = runCtl({"release", "create", "--key", dir.filePath("k.key"), "--product", "vendor-tool", "--version", "2.0.0", "--external", dir.filePath("a.json"), "--external", dir.filePath("b.json"),
                    "--out-dir", dir.filePath("out"), "--released", "2026-12-18T00:00:00Z"}, env);
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QFile mf(dir.filePath("out/manifest.json"));
        QVERIFY(mf.open(QIODevice::ReadOnly));
        const QByteArray json = mf.readAll();
        QString why;
        const auto m = parseM(json, &why);
        QVERIFY2(m, qPrintable(why));
        QCOMPARE(m->product, std::string("vendor-tool"));
        const Artifact *hosted = m->artifactFor("linux-x64"), *pinned = m->artifactFor("windows-x64");
        QVERIFY(hosted && pinned);
        QCOMPARE(hosted->asset, QString("setup-linux.run"));
        QCOMPARE(hosted->sha256, crypto::sha256Hex(bytes));
        QCOMPARE(hosted->size, qint64(bytes.size()));
        QCOMPARE(hosted->installer->args, std::vector<std::string>{"--quiet"});
        QCOMPARE(hosted->installer->timeoutMinutes, 30);
        QCOMPARE(pinned->url, QString("https://download.example.org/qt-online-installer.exe"));
        QCOMPARE(pinned->installer->license->name, std::string("LGPL-3.0"));
        QFile sig(dir.filePath("out/manifest.json.sig"));
        QVERIFY(sig.open(QIODevice::ReadOnly));
        QVERIFY2(QtBytes::text(SignedDocument::verify(QtBytes::view(json), QtBytes::view(sig.readAll()), QtBytes::view(crypto::toBase64(kp.publicKey).toUtf8()))).isEmpty(), "the manifest must be signed");

        // a plain-http address is refused where the manifest is built, so it can never be published
        r = runCtl({"release", "create", "--key", dir.filePath("k.key"), "--product", "vendor-tool", "--version", "2.0.0", "--external", dir.filePath("d.json"), "--out-dir", dir.filePath("out2")}, env);
        QVERIFY(r.code != 0);
        QVERIFY2(r.err.contains("rejected by agents"), qPrintable(r.err));
        // no product/version for an installer-only release
        r = runCtl({"release", "create", "--key", dir.filePath("k.key"), "--external", dir.filePath("a.json"), "--out-dir", dir.filePath("out3")}, env);
        QVERIFY(r.code != 0);
    }

    // updraftctl's blocking HTTP (measuring vendor downloads): follows a redirect to another host, drops the token on
    // the way, streams the body, and refuses a loop.
    void httpSyncFollowsRedirectsSafely()
    {
        updraft::test::FakeGitHub gh;
        QVERIFY(gh.start());
        const QByteArray data(300000, 'v');
        const qint64 id = gh.addAsset("acme", "tool", "v1", "setup.exe", data);
        gh.rawResponses["/vendor"] = "HTTP/1.1 302 Found\r\nLocation: " + gh.altBaseUrl().toEncoded() + "/dl/" + QByteArray::number(id)
                                     + "\r\nContent-Length: 0\r\n\r\n";
        gh.rawResponses["/loop"] = "HTTP/1.1 302 Found\r\nLocation: /loop\r\nContent-Length: 0\r\n\r\n";

        updraft::io::HttpRequest req;
        req.url = (gh.baseUrl().toString() + "/vendor").toStdString();
        req.setHeader("Authorization", "Bearer secret");
        QCryptographicHash hash(QCryptographicHash::Sha256);
        qint64 size = 0;
        HttpSync::Options o;
        o.followRedirects = true;
        o.onChunk = [&](std::string_view b) { size += qint64(b.size()); hash.addData(QByteArrayView(b.data(), qsizetype(b.size()))); return true; };
        const HttpSync::Reply r = served([&] { return HttpSync::run(req, o); });
        QVERIFY2(r.error.empty(), r.error.c_str());
        QCOMPARE(r.status, 200);
        QCOMPARE(size, qint64(data.size()));
        QCOMPARE(hash.result(), QCryptographicHash::hash(data, QCryptographicHash::Sha256));
        const auto dl = gh.requestsMatching("/dl/");
        QCOMPARE(dl.size(), 1);
        QVERIFY2(!dl[0].headers.contains("authorization"), "token followed the redirect to another origin");

        req.url = (gh.baseUrl().toString() + "/loop").toStdString();
        QCOMPARE(served([&] { return HttpSync::run(req, o); }).error, std::string("too many redirects"));
        // without followRedirects the 302 itself is the answer
        QCOMPARE(served([&] { return HttpSync::run(req); }).status, 302);
    }

    void promoteRolloutRecallSemantics()
    {
        const crypto::KeyPair kp = crypto::generateKeyPair();
        auto ed = PolicyEditor::empty();
        QCOMPARE(ed.promote("app", "stable", "1.0.0"), std::string());
        QVERIFY(ed.finish(QtBytes::view(kp.secretKey), nullptr));
        QCOMPARE(ed.promote("app", "stable", "1.1.0", 10), std::string());
        QVERIFY(ed.warnings().empty());   // previous (1.0.0) exists: no warning
        const auto s = ed.finish(QtBytes::view(kp.secretKey), nullptr);
        QVERIFY(s);
        QCOMPARE(s->serial, 2);
        QVERIFY2(QtBytes::text(SignedDocument::verify(s->json, s->signature, QtBytes::view(crypto::toBase64(kp.publicKey).toUtf8()))).isEmpty(), "signature must verify");
        const Policy pol = parsePolicy(s->json);
        const auto &c = pol.products.at("app").channels.at("stable");
        QCOMPARE(c.version.toString(), QStringLiteral("1.1.0"));
        QCOMPARE(c.rolloutPct, 10);
        QCOMPARE(c.previous->toString(), QStringLiteral("1.0.0"));

        // staged rollout: some machines get 1.1.0, the rest stay on 1.0.0; at 100% everybody moves
        int on11 = 0;
        for (int i = 0; i < 400; ++i) {
            ResolveContext ctx;
            ctx.product = "app"; ctx.platform = "linux-x64"; ctx.machineId = "m" + std::to_string(i);
            ctx.installed = base::Version::parse("1.0.0");
            const auto r = pol.resolve(ctx);
            if (r.target && r.target->toString() == "1.1.0") ++on11;
        }
        QVERIFY2(on11 > 10 && on11 < 90, qPrintable(QString::number(on11)));
        QCOMPARE(ed.setRollout("app", "stable", 100), std::string());

        QCOMPARE(ed.recall("app", "1.1.0"), std::string());
        const auto r = ed.finish(QtBytes::view(kp.secretKey), nullptr);
        const Policy after = parsePolicy(r->json);
        QCOMPARE(after.products.at("app").channels.at("stable").version.toString(), std::string("1.0.0"));
        QVERIFY(after.products.at("app").isRecalled(*base::Version::parse("1.1.0")));
        ResolveContext on;
        on.product = "app"; on.platform = "linux-x64"; on.machineId = "m"; on.installed = base::Version::parse("1.1.0");
        const auto down = after.resolve(on);
        QCOMPARE(down.action, Resolution::Action::Downgrade);
        QCOMPARE(down.target->toString(), QStringLiteral("1.0.0"));
        QVERIFY2(!ed.promote("app", "stable", "1.1.0").empty(), "promoting a recalled version must be refused");
        QCOMPARE(ed.unrecall("app", "1.1.0"), std::string());
    }

    void editorRejectsBadInput()
    {
        auto ed = PolicyEditor::empty();
        QVERIFY(!ed.promote("app", "stable", "banana").empty());
        QVERIFY(!ed.promote("app", "stable", "1.0.0", 101).empty());
        QVERIFY(!ed.promote("", "stable", "1.0.0").empty());
        QVERIFY(!ed.recall("ghost", "1.0.0").empty());
        QCOMPARE(ed.promote("app", "stable", "1.0.0"), std::string());
        QVERIFY2(!ed.recall("app", "1.0.0").empty(), "channel targets 1.0.0 and has nothing to fall back to");
        QCOMPARE(ed.recall("app", "1.0.0", "0.9.0"), std::string());   // explicit fallback
        QVERIFY(!ed.pin("app", "bogus", "1.0.0").empty());
        QVERIFY(!ed.pin("app", "machine:", "1.0.0").empty());
        QCOMPARE(ed.pin("app", "machine:abc", "0.9.0"), std::string());
        QVERIFY(!ed.unpin("app", "machine:zzz").empty());
        QCOMPARE(ed.unpin("app", "machine:abc"), std::string());
        QVERIFY(!PolicyEditor::parse("{not json"));
        QVERIFY(!PolicyEditor::parse(R"({"serial":1,"products":{"a":{"channels":{"stable":{"version":"x"}}}}})"));
        std::string why;
        QVERIFY(!ed.finish("short-key", &why));   // a bad key is an error, not a silently unsigned policy
        QVERIFY(base::Text::contains(why, "signing failed"));
    }

    void editorPreservesUnknownFieldsAndRecallWarnsAboutPins()
    {
        const crypto::KeyPair kp = crypto::generateKeyPair();
        auto ed = PolicyEditor::parse(R"({"serial":7,"x_note":"keep me","products":{"app":{"channels":{"stable":{"version":"2.0.0","previous":"1.0.0"}},"pins":{"machine:m1":"2.0.0"},"extra":1}}})");
        QVERIFY(ed);
        QCOMPARE(ed->recall("app", "2.0.0"), std::string());
        QVERIFY(base::Text::contains(base::Text::join(ed->warnings(), "\n"), "pin machine:m1"));
        const auto s = ed->finish(QtBytes::view(kp.secretKey), nullptr);
        QCOMPARE(s->serial, 8);
        QVERIFY(base::Text::contains(s->json, "x_note") && base::Text::contains(s->json, "\"extra\""));
    }

    void editorWritesScheduleKeysAndOnlyThenMarksTheFormat()
    {
        const crypto::KeyPair kp = crypto::generateKeyPair();
        auto ed = PolicyEditor::parse(R"({"serial":1,"products":{"app":{"channels":{"stable":{"version":"1.0.0"}}}}})");
        QVERIFY(ed);
        // a plain policy stays format 1: older agents read it
        QVERIFY(!QJsonDocument::fromJson(QByteArray::fromStdString(ed->finish(QtBytes::view(kp.secretKey), nullptr)->json)).object().contains("format"));
        QCOMPARE(ed->promote("app", "stable", "2.0.0", 10), std::string());
        PolicyEditor::ChannelOptions o;
        o.installAt = std::string("2099-12-20T02:00:00Z");
        o.predownload = true;
        o.next = std::string("2.1.0");
        o.forceAfterHours = 72;
        QCOMPARE(ed->setChannelOptions("app", "stable", o), std::string());
        QCOMPARE(ed->setSchedule("app", "lab", QtJson::fromQt(QJsonObject{{"days", QJsonArray{"sat"}}, {"at", "03:00"}})), std::string());
        auto s = ed->finish(QtBytes::view(kp.secretKey), nullptr);
        QVERIFY(s);
        const Policy pol = parsePolicy(s->json);
        QCOMPARE(pol.format, 2);
        const ChannelTarget &t = pol.products.at("app").channels.at("stable");
        QVERIFY(t.installAt && t.predownload && t.next && t.forceAfterHours == 72);
        QVERIFY(pol.products.at("app").schedules.count("host-group:lab"));
        // promoting the next version drops the old version's date and the announcement it just fulfilled
        QCOMPARE(ed->promote("app", "stable", "2.1.0", 100), std::string());
        s = ed->finish(QtBytes::view(kp.secretKey), nullptr);
        const Policy pol1 = parsePolicy(s->json);
        const ChannelTarget &t2 = pol1.products.at("app").channels.at("stable");
        QVERIFY(!t2.installAt && !t2.next && t2.predownload);
        // removing everything new returns it to format 1
        PolicyEditor::ChannelOptions off;
        off.predownload = false;
        QCOMPARE(ed->setChannelOptions("app", "stable", off), std::string());
        QCOMPARE(ed->clearSchedule("app", "lab"), std::string());
        QVERIFY(!QJsonDocument::fromJson(QByteArray::fromStdString(ed->finish(QtBytes::view(kp.secretKey), nullptr)->json)).object().contains("format"));
        // bad input
        PolicyEditor::ChannelOptions bad;
        bad.installAt = std::string("tonight");
        QVERIFY(!ed->setChannelOptions("app", "stable", bad).empty());
        bad = {};
        bad.next = std::string("x");
        QVERIFY(!ed->setChannelOptions("app", "stable", bad).empty());
        QVERIFY(!ed->setChannelOptions("app", "nochannel", off).empty());
        QVERIFY(!ed->setSchedule("app", "", QtJson::fromQt(QJsonObject{{"at", "03:00"}})).empty());
        QVERIFY(!ed->setSchedule("app", "lab", QtJson::fromQt(QJsonObject{{"at", "nope"}})).empty());
        QVERIFY(!ed->clearSchedule("app", "lab").empty());
    }

    void manifestBuilderValidatesAndSigns()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        const auto lin = f.makePackage("1.0.0", {{"a", "x"}}, &why, "linux-x64");
        const auto mac = f.makePackage("1.0.0", {{"a", "x"}}, &why, "macos-arm64");
        const auto other = f.makePackage("2.0.0", {{"a", "x"}}, &why, "windows-x64");
        QVERIFY2(!lin.pkg.isEmpty() && !mac.pkg.isEmpty() && !other.pkg.isEmpty(), qPrintable(why));
        ManifestInput in;
        in.packages = {lin.path.toStdString(), mac.path.toStdString()};
        in.released = "2026-12-01T10:00:00Z";
        in.upgradeFrom = ">=0.9.0";
        const auto ok = ManifestBuilder::build(in, QtBytes::view(f.keys.secretKey));
        QVERIFY2(ok, ok ? "" : ok.error().message.c_str());
        QVERIFY(QtBytes::text(SignedDocument::verify(ok->json, ok->signature, QtBytes::view(crypto::toBase64(f.keys.publicKey).toUtf8()))).isEmpty());
        const auto m = parseM(ok->json, &why);
        QVERIFY2(m, qPrintable(why));
        QCOMPARE(m->artifacts.size(), 2);
        QVERIFY(m->artifactFor("macos-arm64"));
        QCOMPARE(QString::fromStdString(m->artifacts[0].sha256), crypto::sha256Hex(lin.pkg));
        // reproducible: same inputs, same bytes
        QCOMPARE(ManifestBuilder::build(in, QtBytes::view(f.keys.secretKey))->json, ok->json);
        // mixed versions, duplicates and empty input are refused
        in.packages = {lin.path.toStdString(), other.path.toStdString()};
        QVERIFY(!ManifestBuilder::build(in, QtBytes::view(f.keys.secretKey)));
        in.packages = {lin.path.toStdString(), lin.path.toStdString()};
        QVERIFY(!ManifestBuilder::build(in, QtBytes::view(f.keys.secretKey)));
        in.packages = {};
        QVERIFY(!ManifestBuilder::build(in, QtBytes::view(f.keys.secretKey)));
        in.packages = {lin.path.toStdString()};
        in.upgradeFrom = "not-a-range";
        QVERIFY2(!ManifestBuilder::build(in, QtBytes::view(f.keys.secretKey)), "a manifest agents would reject must not be produced");
    }

    void cliPublishesAndTheAgentFollowsPolicy()
    {
        Fixture f;
        QVERIFY(f.init());
        f.gh.requiredToken = "s3cret";
        QString why;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        const auto v2 = f.makePackage("2.0.0", {{"app.txt", "two"}}, &why);
        QVERIFY2(!v1.pkg.isEmpty() && !v2.pkg.isEmpty(), qPrintable(why));

        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("GITHUB_TOKEN", "s3cret");
        const QString api = f.gh.baseUrl().toString();
        const QString keyPrefix = f.root + "/signing";
        const QStringList common = {"--api", api};

        // keygen: secret key file is private, public key is printed, overwriting is refused
        auto kg = runCtl({"keygen", "--out", keyPrefix}, env);
        QCOMPARE(kg.code, 0);
        const QString pub = QString::fromUtf8(readAll(keyPrefix + ".pub")).trimmed();
        QVERIFY(kg.out.contains(pub));
        QVERIFY(!kg.out.contains(QString::fromUtf8(readAll(keyPrefix + ".key")).trimmed()));
#ifndef Q_OS_WIN
        QCOMPARE(QFileInfo(keyPrefix + ".key").permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther | QFileDevice::WriteGroup | QFileDevice::WriteOther), QFileDevice::Permissions());
#endif
        QCOMPARE(runCtl({"keygen", "--out", keyPrefix}, env).code, 1);

        // release create: wrong token is a clear failure and uploads nothing
        QProcessEnvironment bad = env;
        bad.insert("GITHUB_TOKEN", "wrong");
        auto fail = runCtl(QStringList{"release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", v1.path} + common, bad);
        QCOMPARE(fail.code, 1);
        QVERIFY2(fail.err.contains("401") || fail.err.contains("token"), qPrintable(fail.err));
        QVERIFY(f.gh.assetNames("acme", "app", "v1.0.0").isEmpty());

        // a notes file that is not there is a mistake, not empty notes
        const auto missing = runCtl(QStringList{"release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", "--notes-file", f.root + "/none.md", v1.path} + common, env);
        QCOMPARE(missing.code, 1);
        QVERIFY2(missing.err.contains("none.md"), qPrintable(missing.err));
        QVERIFY(f.gh.assetNames("acme", "app", "v1.0.0").isEmpty());
        QVERIFY(writeFile(f.root + "/notes.md", "## What's new\n"));

        for (const auto &v : {std::pair{QString("1.0.0"), v1.path}, std::pair{QString("2.0.0"), v2.path}}) {
            const auto r = runCtl(QStringList{"release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", "--notes-file", f.root + "/notes.md", v.second} + common, env);
            QVERIFY2(r.code == 0, qPrintable(r.err));
        }
        QVERIFY(f.gh.assetNames("acme", "app", "v1.0.0").contains("manifest.json.sig"));
        QCOMPARE(runCtl(QStringList{"release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", v1.path} + common, env).code, 1);   // tag exists

        auto promote = [&](const QStringList &a) { return runCtl(QStringList{"policy"} + a + QStringList{"--repo", "acme/policy", "--key", keyPrefix + ".key", "--push"} + common, env); };

        // the agent trusts only the CLI-generated public key
        AgentConfig cfg = f.config();
        cfg.publicKey = pub.toUtf8();
        cfg.github.token = "s3cret";
        AgentEngine e(cfg);
        std::string err;
        QVERIFY(e.start(&err));

        auto step = promote({"promote", "acme-app", "1.0.0"});
        QVERIFY2(step.code == 0, qPrintable(step.err));
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QStringLiteral("1.0.0"));
        QCOMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("one"));

        // staged: 2.0.0 at 0% -> nobody moves; 100% -> everybody does
        step = promote({"promote", "acme-app", "2.0.0", "--rollout", "0"});
        QVERIFY2(step.code == 0, qPrintable(step.err));
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QStringLiteral("1.0.0"));
        step = promote({"rollout", "acme-app", "100"});
        QVERIFY2(step.code == 0, qPrintable(step.err));
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QStringLiteral("2.0.0"));

        // recall -> automatic downgrade
        step = promote({"recall", "acme-app", "2.0.0"});
        QVERIFY2(step.code == 0, qPrintable(step.err));
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QStringLiteral("1.0.0"));
        QCOMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("one"));

        // serial increased with every edit and the stored pair verifies with the CLI's own verify command
        QCOMPARE(parsePolicy(f.gh.fileData("acme", "policy", "channels.json")).serial, std::int64_t(4));   // promote, promote, rollout, recall
        QVERIFY(writeFile(f.root + "/pol/channels.json", f.gh.fileData("acme", "policy", "channels.json")));
        QVERIFY(writeFile(f.root + "/pol/channels.json.sig", f.gh.fileData("acme", "policy", "channels.json.sig")));
        const auto ver = runCtl({"verify", f.root + "/pol/channels.json", "--pubkey", pub}, env);
        QVERIFY2(ver.code == 0 && ver.out.contains("serial 4"), qPrintable(ver.out + ver.err));
        // a tampered document does not verify
        QVERIFY(writeFile(f.root + "/pol/channels.json", f.gh.fileData("acme", "policy", "channels.json") + " "));
        QCOMPARE(runCtl({"verify", f.root + "/pol/channels.json", "--pubkey", pub}, env).code, 1);

        // local (offline) mode: edit a file, then `show`
        const QString local = f.root + "/local/channels.json";
        QDir().mkpath(f.root + "/local");
        auto lp = runCtl({"policy", "promote", "acme-app", "3.0.0", "--file", local, "--key", keyPrefix + ".key"}, env);
        QVERIFY2(lp.code == 0, qPrintable(lp.err));
        QVERIFY(QFileInfo::exists(local + ".sig"));
        QVERIFY(runCtl({"policy", "show", "--file", local}, env).out.contains("3.0.0"));
    }
    void deltaTravelsFromTheCliToTheAgent()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why;
        QByteArray big(200'000, Qt::Uninitialized);
        QRandomGenerator rng(9);
        for (char &c : big) c = char(rng.bounded(256u));
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}, {"big.bin", big}}, &why);
        const auto v2 = f.makePackage("2.0.0", {{"app.txt", "two"}, {"big.bin", big}}, &why);
        QVERIFY2(!v1.pkg.isEmpty() && !v2.pkg.isEmpty(), qPrintable(why));
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("GITHUB_TOKEN", "t0k");
        f.gh.requiredToken = "t0k";
        const QStringList common = {"--api", f.gh.baseUrl().toString()};
        const QString keyPrefix = f.root + "/signing";
        QCOMPARE(runCtl({"keygen", "--out", keyPrefix}, env).code, 0);
        const QString pub = QString::fromUtf8(readAll(keyPrefix + ".pub")).trimmed();

        const auto d = runCtl({"delta", v1.path, v2.path, "-o", f.root + "/d.udelta", "--level", "5"}, env);
        QVERIFY2(d.code == 0, qPrintable(d.err));
        QVERIFY(QFileInfo(f.root + "/d.udelta").size() < v2.pkg.size() / 5);
        // a delta that does not rebuild a package of the release is refused before anything is uploaded
        QCOMPARE(runCtl(QStringList{"release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", "--delta", "1.0.0=" + f.root + "/d.udelta", v1.path} + common, env).code, 1);
        QVERIFY(f.gh.assetNames("acme", "app", "v1.0.0").isEmpty());

        QCOMPARE(runCtl(QStringList{"release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", v1.path} + common, env).code, 0);
        const auto r2 = runCtl(QStringList{"release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", "--delta", "1.0.0=" + f.root + "/d.udelta", v2.path} + common, env);
        QVERIFY2(r2.code == 0, qPrintable(r2.err));
        QVERIFY(f.gh.assetNames("acme", "app", "v2.0.0").contains("d.udelta"));

        AgentConfig cfg = f.config();
        cfg.publicKey = pub.toUtf8();
        cfg.github.token = "t0k";
        AgentEngine e(cfg);
        std::string err;
        QVERIFY(e.start(&err));
        auto promote = [&](const QStringList &a) { return runCtl(QStringList{"policy"} + a + QStringList{"--repo", "acme/policy", "--key", keyPrefix + ".key", "--push"} + common, env); };
        QVERIFY(promote({"promote", "acme-app", "1.0.0"}).code == 0);
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QStringLiteral("1.0.0"));
        QVERIFY(promote({"promote", "acme-app", "2.0.0"}).code == 0);
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QStringLiteral("2.0.0"));
        QCOMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("two"));
        bool usedDelta = false;
        for (const auto &v : updraft::QtJson::toQt(e.history(50)).toArray()) usedDelta |= v.toObject().value("message").toString().contains("rebuilt from a delta");
        QVERIFY(usedDelta);
    }
};

QTEST_MAIN(TstPublish)
#include "tst_publish.moc"
