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
#include "Test.h"
#include <QtCore>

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

public:
    void vendorInstallersAreDescribedHashedAndSigned()
    {
        QTemporaryDir dir;
        REQUIRE(dir.isValid());
        const crypto::KeyPair kp = crypto::generateKeyPair();
        QFile key(dir.filePath("k.key"));
        REQUIRE(key.open(QIODevice::WriteOnly));
        key.write(crypto::toBase64(kp.secretKey).toUtf8());
        key.close();
        const QByteArray bytes = "#!/bin/sh\nexit 0\n";
        QFile inst(dir.filePath("setup-linux.run"));
        REQUIRE(inst.open(QIODevice::WriteOnly));
        inst.write(bytes);
        inst.close();
        const QProcessEnvironment env;

        auto r = runCtl({"external", "add", dir.filePath("setup-linux.run"), "--platform", "linux-x64", "--type", "custom", "--arg", "--quiet", "--timeout-min", "30", "-o", dir.filePath("a.json")}, env);
        REQUIRE_MESSAGE(r.code == 0, qPrintable(r.err));
        r = runCtl({"external", "add", "--url", "https://download.example.org/qt-online-installer.exe", "--platform", "windows-x64", "--type", "qtifw",
                    "--sha256", QString(64, 'a'), "--size", "4096", "--license-name", "LGPL-3.0", "--license-url", "https://www.gnu.org/licenses/lgpl-3.0.txt", "-o", dir.filePath("b.json")}, env);
        REQUIRE_MESSAGE(r.code == 0, qPrintable(r.err));
        REQUIRE(runCtl({"external", "add", dir.filePath("setup-linux.run"), "--platform", "linux-x64", "-o", dir.filePath("c.json")}, env).code != 0);   // cannot tell the type: asks for --type
        REQUIRE(runCtl({"external", "add", "--url", "http://plain.example/x.exe", "--platform", "windows-x64", "--type", "nsis", "--sha256", QString(64, 'b'), "--size", "1", "-o", dir.filePath("d.json")}, env).code == 0);   // the spec itself is fine...

        r = runCtl({"release", "create", "--key", dir.filePath("k.key"), "--product", "vendor-tool", "--version", "2.0.0", "--external", dir.filePath("a.json"), "--external", dir.filePath("b.json"),
                    "--out-dir", dir.filePath("out"), "--released", "2026-12-18T00:00:00Z"}, env);
        REQUIRE_MESSAGE(r.code == 0, qPrintable(r.err));
        QFile mf(dir.filePath("out/manifest.json"));
        REQUIRE(mf.open(QIODevice::ReadOnly));
        const QByteArray json = mf.readAll();
        QString why;
        const auto m = parseM(json, &why);
        REQUIRE_MESSAGE(m, qPrintable(why));
        UPDRAFT_COMPARE(m->product, std::string("vendor-tool"));
        const Artifact *hosted = m->artifactFor("linux-x64"), *pinned = m->artifactFor("windows-x64");
        REQUIRE((hosted && pinned));
        UPDRAFT_COMPARE(hosted->asset, QString("setup-linux.run"));
        UPDRAFT_COMPARE(hosted->sha256, crypto::sha256Hex(bytes));
        UPDRAFT_COMPARE(hosted->size, qint64(bytes.size()));
        UPDRAFT_COMPARE(hosted->installer->args, std::vector<std::string>{"--quiet"});
        UPDRAFT_COMPARE(hosted->installer->timeoutMinutes, 30);
        UPDRAFT_COMPARE(pinned->url, QString("https://download.example.org/qt-online-installer.exe"));
        UPDRAFT_COMPARE(pinned->installer->license->name, std::string("LGPL-3.0"));
        QFile sig(dir.filePath("out/manifest.json.sig"));
        REQUIRE(sig.open(QIODevice::ReadOnly));
        REQUIRE_MESSAGE(QtBytes::text(SignedDocument::verify(QtBytes::view(json), QtBytes::view(sig.readAll()), QtBytes::view(crypto::toBase64(kp.publicKey).toUtf8()))).isEmpty(), "the manifest must be signed");

        // a plain-http address is refused where the manifest is built, so it can never be published
        r = runCtl({"release", "create", "--key", dir.filePath("k.key"), "--product", "vendor-tool", "--version", "2.0.0", "--external", dir.filePath("d.json"), "--out-dir", dir.filePath("out2")}, env);
        REQUIRE(r.code != 0);
        REQUIRE_MESSAGE(r.err.contains("rejected by agents"), qPrintable(r.err));
        // no product/version for an installer-only release
        r = runCtl({"release", "create", "--key", dir.filePath("k.key"), "--external", dir.filePath("a.json"), "--out-dir", dir.filePath("out3")}, env);
        REQUIRE(r.code != 0);
    }

    // updraftctl's blocking HTTP (measuring vendor downloads): follows a redirect to another host, drops the token on
    // the way, streams the body, and refuses a loop.
    void httpSyncFollowsRedirectsSafely()
    {
        updraft::test::FakeGitHub gh;
        REQUIRE(gh.start());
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
        REQUIRE_MESSAGE(r.error.empty(), r.error.c_str());
        UPDRAFT_COMPARE(r.status, 200);
        UPDRAFT_COMPARE(size, qint64(data.size()));
        UPDRAFT_COMPARE(hash.result(), QCryptographicHash::hash(data, QCryptographicHash::Sha256));
        const auto dl = gh.requestsMatching("/dl/");
        UPDRAFT_COMPARE(dl.size(), 1);
        REQUIRE_MESSAGE(!dl[0].headers.contains("authorization"), "token followed the redirect to another origin");

        req.url = (gh.baseUrl().toString() + "/loop").toStdString();
        UPDRAFT_COMPARE(served([&] { return HttpSync::run(req, o); }).error, std::string("too many redirects"));
        // without followRedirects the 302 itself is the answer
        UPDRAFT_COMPARE(served([&] { return HttpSync::run(req); }).status, 302);
    }

    void promoteRolloutRecallSemantics()
    {
        const crypto::KeyPair kp = crypto::generateKeyPair();
        auto ed = PolicyEditor::empty();
        UPDRAFT_COMPARE(ed.promote("app", "stable", "1.0.0"), std::string());
        REQUIRE(ed.finish(QtBytes::view(kp.secretKey), nullptr));
        UPDRAFT_COMPARE(ed.promote("app", "stable", "1.1.0", 10), std::string());
        REQUIRE(ed.warnings().empty());   // previous (1.0.0) exists: no warning
        const auto s = ed.finish(QtBytes::view(kp.secretKey), nullptr);
        REQUIRE(s);
        UPDRAFT_COMPARE(s->serial, 2);
        REQUIRE_MESSAGE(QtBytes::text(SignedDocument::verify(s->json, s->signature, QtBytes::view(crypto::toBase64(kp.publicKey).toUtf8()))).isEmpty(), "signature must verify");
        const Policy pol = parsePolicy(s->json);
        const auto &c = pol.products.at("app").channels.at("stable");
        UPDRAFT_COMPARE(c.version.toString(), QStringLiteral("1.1.0"));
        UPDRAFT_COMPARE(c.rolloutPct, 10);
        UPDRAFT_COMPARE(c.previous->toString(), QStringLiteral("1.0.0"));

        // staged rollout: some machines get 1.1.0, the rest stay on 1.0.0; at 100% everybody moves
        int on11 = 0;
        for (int i = 0; i < 400; ++i) {
            ResolveContext ctx;
            ctx.product = "app"; ctx.platform = "linux-x64"; ctx.machineId = "m" + std::to_string(i);
            ctx.installed = base::Version::parse("1.0.0");
            const auto r = pol.resolve(ctx);
            if (r.target && r.target->toString() == "1.1.0") ++on11;
        }
        REQUIRE_MESSAGE((on11 > 10 && on11 < 90), qPrintable(QString::number(on11)));
        UPDRAFT_COMPARE(ed.setRollout("app", "stable", 100), std::string());

        UPDRAFT_COMPARE(ed.recall("app", "1.1.0"), std::string());
        const auto r = ed.finish(QtBytes::view(kp.secretKey), nullptr);
        const Policy after = parsePolicy(r->json);
        UPDRAFT_COMPARE(after.products.at("app").channels.at("stable").version.toString(), std::string("1.0.0"));
        REQUIRE(after.products.at("app").isRecalled(*base::Version::parse("1.1.0")));
        ResolveContext on;
        on.product = "app"; on.platform = "linux-x64"; on.machineId = "m"; on.installed = base::Version::parse("1.1.0");
        const auto down = after.resolve(on);
        UPDRAFT_COMPARE(down.action, Resolution::Action::Downgrade);
        UPDRAFT_COMPARE(down.target->toString(), QStringLiteral("1.0.0"));
        REQUIRE_MESSAGE(!ed.promote("app", "stable", "1.1.0").empty(), "promoting a recalled version must be refused");
        UPDRAFT_COMPARE(ed.unrecall("app", "1.1.0"), std::string());
    }

    void editorRejectsBadInput()
    {
        auto ed = PolicyEditor::empty();
        REQUIRE(!ed.promote("app", "stable", "banana").empty());
        REQUIRE(!ed.promote("app", "stable", "1.0.0", 101).empty());
        REQUIRE(!ed.promote("", "stable", "1.0.0").empty());
        REQUIRE(!ed.recall("ghost", "1.0.0").empty());
        UPDRAFT_COMPARE(ed.promote("app", "stable", "1.0.0"), std::string());
        REQUIRE_MESSAGE(!ed.recall("app", "1.0.0").empty(), "channel targets 1.0.0 and has nothing to fall back to");
        UPDRAFT_COMPARE(ed.recall("app", "1.0.0", "0.9.0"), std::string());   // explicit fallback
        REQUIRE(!ed.pin("app", "bogus", "1.0.0").empty());
        REQUIRE(!ed.pin("app", "machine:", "1.0.0").empty());
        UPDRAFT_COMPARE(ed.pin("app", "machine:abc", "0.9.0"), std::string());
        REQUIRE(!ed.unpin("app", "machine:zzz").empty());
        UPDRAFT_COMPARE(ed.unpin("app", "machine:abc"), std::string());
        REQUIRE(!PolicyEditor::parse("{not json"));
        REQUIRE(!PolicyEditor::parse(R"({"serial":1,"products":{"a":{"channels":{"stable":{"version":"x"}}}}})"));
        std::string why;
        REQUIRE(!ed.finish("short-key", &why));   // a bad key is an error, not a silently unsigned policy
        REQUIRE(base::Text::contains(why, "signing failed"));
    }

    void editorPreservesUnknownFieldsAndRecallWarnsAboutPins()
    {
        const crypto::KeyPair kp = crypto::generateKeyPair();
        auto ed = PolicyEditor::parse(R"({"serial":7,"x_note":"keep me","products":{"app":{"channels":{"stable":{"version":"2.0.0","previous":"1.0.0"}},"pins":{"machine:m1":"2.0.0"},"extra":1}}})");
        REQUIRE(ed);
        UPDRAFT_COMPARE(ed->recall("app", "2.0.0"), std::string());
        REQUIRE(base::Text::contains(base::Text::join(ed->warnings(), "\n"), "pin machine:m1"));
        const auto s = ed->finish(QtBytes::view(kp.secretKey), nullptr);
        UPDRAFT_COMPARE(s->serial, 8);
        REQUIRE((base::Text::contains(s->json, "x_note") && base::Text::contains(s->json, "\"extra\"")));
    }

    void editorWritesScheduleKeysAndOnlyThenMarksTheFormat()
    {
        const crypto::KeyPair kp = crypto::generateKeyPair();
        auto ed = PolicyEditor::parse(R"({"serial":1,"products":{"app":{"channels":{"stable":{"version":"1.0.0"}}}}})");
        REQUIRE(ed);
        // a plain policy stays format 1: older agents read it
        REQUIRE(!QJsonDocument::fromJson(QByteArray::fromStdString(ed->finish(QtBytes::view(kp.secretKey), nullptr)->json)).object().contains("format"));
        UPDRAFT_COMPARE(ed->promote("app", "stable", "2.0.0", 10), std::string());
        PolicyEditor::ChannelOptions o;
        o.installAt = std::string("2099-12-20T02:00:00Z");
        o.predownload = true;
        o.next = std::string("2.1.0");
        o.forceAfterHours = 72;
        UPDRAFT_COMPARE(ed->setChannelOptions("app", "stable", o), std::string());
        UPDRAFT_COMPARE(ed->setSchedule("app", "lab", QtJson::fromQt(QJsonObject{{"days", QJsonArray{"sat"}}, {"at", "03:00"}})), std::string());
        auto s = ed->finish(QtBytes::view(kp.secretKey), nullptr);
        REQUIRE(s);
        const Policy pol = parsePolicy(s->json);
        UPDRAFT_COMPARE(pol.format, 2);
        const ChannelTarget &t = pol.products.at("app").channels.at("stable");
        REQUIRE((t.installAt && t.predownload && t.next && t.forceAfterHours == 72));
        REQUIRE(pol.products.at("app").schedules.count("host-group:lab"));
        // promoting the next version drops the old version's date and the announcement it just fulfilled
        UPDRAFT_COMPARE(ed->promote("app", "stable", "2.1.0", 100), std::string());
        s = ed->finish(QtBytes::view(kp.secretKey), nullptr);
        const Policy pol1 = parsePolicy(s->json);
        const ChannelTarget &t2 = pol1.products.at("app").channels.at("stable");
        REQUIRE((!t2.installAt && !t2.next && t2.predownload));
        // removing everything new returns it to format 1
        PolicyEditor::ChannelOptions off;
        off.predownload = false;
        UPDRAFT_COMPARE(ed->setChannelOptions("app", "stable", off), std::string());
        UPDRAFT_COMPARE(ed->clearSchedule("app", "lab"), std::string());
        REQUIRE(!QJsonDocument::fromJson(QByteArray::fromStdString(ed->finish(QtBytes::view(kp.secretKey), nullptr)->json)).object().contains("format"));
        // bad input
        PolicyEditor::ChannelOptions bad;
        bad.installAt = std::string("tonight");
        REQUIRE(!ed->setChannelOptions("app", "stable", bad).empty());
        bad = {};
        bad.next = std::string("x");
        REQUIRE(!ed->setChannelOptions("app", "stable", bad).empty());
        REQUIRE(!ed->setChannelOptions("app", "nochannel", off).empty());
        REQUIRE(!ed->setSchedule("app", "", QtJson::fromQt(QJsonObject{{"at", "03:00"}})).empty());
        REQUIRE(!ed->setSchedule("app", "lab", QtJson::fromQt(QJsonObject{{"at", "nope"}})).empty());
        REQUIRE(!ed->clearSchedule("app", "lab").empty());
    }

    void manifestBuilderValidatesAndSigns()
    {
        Fixture f;
        REQUIRE(f.init());
        QString why;
        const auto lin = f.makePackage("1.0.0", {{"a", "x"}}, &why, "linux-x64");
        const auto mac = f.makePackage("1.0.0", {{"a", "x"}}, &why, "macos-arm64");
        const auto other = f.makePackage("2.0.0", {{"a", "x"}}, &why, "windows-x64");
        REQUIRE_MESSAGE((!lin.pkg.isEmpty() && !mac.pkg.isEmpty() && !other.pkg.isEmpty()), qPrintable(why));
        ManifestInput in;
        in.packages = {lin.path.toStdString(), mac.path.toStdString()};
        in.released = "2026-12-01T10:00:00Z";
        in.upgradeFrom = ">=0.9.0";
        const auto ok = ManifestBuilder::build(in, QtBytes::view(f.keys.secretKey));
        REQUIRE_MESSAGE(ok, (ok ? "" : ok.error().message.c_str()));
        REQUIRE(QtBytes::text(SignedDocument::verify(ok->json, ok->signature, QtBytes::view(crypto::toBase64(f.keys.publicKey).toUtf8()))).isEmpty());
        const auto m = parseM(ok->json, &why);
        REQUIRE_MESSAGE(m, qPrintable(why));
        UPDRAFT_COMPARE(m->artifacts.size(), 2);
        REQUIRE(m->artifactFor("macos-arm64"));
        UPDRAFT_COMPARE(QString::fromStdString(m->artifacts[0].sha256), crypto::sha256Hex(lin.pkg));
        // reproducible: same inputs, same bytes
        UPDRAFT_COMPARE(ManifestBuilder::build(in, QtBytes::view(f.keys.secretKey))->json, ok->json);
        // mixed versions, duplicates and empty input are refused
        in.packages = {lin.path.toStdString(), other.path.toStdString()};
        REQUIRE(!ManifestBuilder::build(in, QtBytes::view(f.keys.secretKey)));
        in.packages = {lin.path.toStdString(), lin.path.toStdString()};
        REQUIRE(!ManifestBuilder::build(in, QtBytes::view(f.keys.secretKey)));
        in.packages = {};
        REQUIRE(!ManifestBuilder::build(in, QtBytes::view(f.keys.secretKey)));
        in.packages = {lin.path.toStdString()};
        in.upgradeFrom = "not-a-range";
        REQUIRE_MESSAGE(!ManifestBuilder::build(in, QtBytes::view(f.keys.secretKey)), "a manifest agents would reject must not be produced");
    }

    void cliPublishesAndTheAgentFollowsPolicy()
    {
        Fixture f;
        REQUIRE(f.init());
        f.gh.requiredToken = "s3cret";
        QString why;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        const auto v2 = f.makePackage("2.0.0", {{"app.txt", "two"}}, &why);
        REQUIRE_MESSAGE((!v1.pkg.isEmpty() && !v2.pkg.isEmpty()), qPrintable(why));

        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("GITHUB_TOKEN", "s3cret");
        const QString api = f.gh.baseUrl().toString();
        const QString keyPrefix = f.root + "/signing";
        const QStringList common = {"--api", api};

        // keygen: secret key file is private, public key is printed, overwriting is refused
        auto kg = runCtl({"keygen", "--out", keyPrefix}, env);
        UPDRAFT_COMPARE(kg.code, 0);
        const QString pub = QString::fromUtf8(readAll(keyPrefix + ".pub")).trimmed();
        REQUIRE(kg.out.contains(pub));
        REQUIRE(!kg.out.contains(QString::fromUtf8(readAll(keyPrefix + ".key")).trimmed()));
#ifndef Q_OS_WIN
        UPDRAFT_COMPARE(QFileInfo(keyPrefix + ".key").permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther | QFileDevice::WriteGroup | QFileDevice::WriteOther), QFileDevice::Permissions());
#endif
        UPDRAFT_COMPARE(runCtl({"keygen", "--out", keyPrefix}, env).code, 1);

        // release create: wrong token is a clear failure and uploads nothing
        QProcessEnvironment bad = env;
        bad.insert("GITHUB_TOKEN", "wrong");
        auto fail = runCtl(QStringList{"release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", v1.path} + common, bad);
        UPDRAFT_COMPARE(fail.code, 1);
        REQUIRE_MESSAGE((fail.err.contains("401") || fail.err.contains("token")), qPrintable(fail.err));
        REQUIRE(f.gh.assetNames("acme", "app", "v1.0.0").isEmpty());

        // a notes file that is not there is a mistake, not empty notes
        const auto missing = runCtl(QStringList{"release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", "--notes-file", f.root + "/none.md", v1.path} + common, env);
        UPDRAFT_COMPARE(missing.code, 1);
        REQUIRE_MESSAGE(missing.err.contains("none.md"), qPrintable(missing.err));
        REQUIRE(f.gh.assetNames("acme", "app", "v1.0.0").isEmpty());
        REQUIRE(writeFile(f.root + "/notes.md", "## What's new\n"));

        for (const auto &v : {std::pair{QString("1.0.0"), v1.path}, std::pair{QString("2.0.0"), v2.path}}) {
            const auto r = runCtl(QStringList{"release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", "--notes-file", f.root + "/notes.md", v.second} + common, env);
            REQUIRE_MESSAGE(r.code == 0, qPrintable(r.err));
        }
        REQUIRE(f.gh.assetNames("acme", "app", "v1.0.0").contains("manifest.json.sig"));
        UPDRAFT_COMPARE(runCtl(QStringList{"release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", v1.path} + common, env).code, 1);   // tag exists

        auto promote = [&](const QStringList &a) { return runCtl(QStringList{"policy"} + a + QStringList{"--repo", "acme/policy", "--key", keyPrefix + ".key", "--push"} + common, env); };

        // the agent trusts only the CLI-generated public key
        AgentConfig cfg = f.config();
        cfg.publicKey = pub.toUtf8();
        cfg.github.token = "s3cret";
        TestEngine e(cfg);
        std::string err;
        REQUIRE(e.start(&err));

        auto step = promote({"promote", "acme-app", "1.0.0"});
        REQUIRE_MESSAGE(step.code == 0, qPrintable(step.err));
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), QStringLiteral("1.0.0"));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("one"));

        // staged: 2.0.0 at 0% -> nobody moves; 100% -> everybody does
        step = promote({"promote", "acme-app", "2.0.0", "--rollout", "0"});
        REQUIRE_MESSAGE(step.code == 0, qPrintable(step.err));
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), QStringLiteral("1.0.0"));
        step = promote({"rollout", "acme-app", "100"});
        REQUIRE_MESSAGE(step.code == 0, qPrintable(step.err));
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), QStringLiteral("2.0.0"));

        // recall -> automatic downgrade
        step = promote({"recall", "acme-app", "2.0.0"});
        REQUIRE_MESSAGE(step.code == 0, qPrintable(step.err));
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), QStringLiteral("1.0.0"));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("one"));

        // serial increased with every edit and the stored pair verifies with the CLI's own verify command
        UPDRAFT_COMPARE(parsePolicy(f.gh.fileData("acme", "policy", "channels.json")).serial, std::int64_t(4));   // promote, promote, rollout, recall
        REQUIRE(writeFile(f.root + "/pol/channels.json", f.gh.fileData("acme", "policy", "channels.json")));
        REQUIRE(writeFile(f.root + "/pol/channels.json.sig", f.gh.fileData("acme", "policy", "channels.json.sig")));
        const auto ver = runCtl({"verify", f.root + "/pol/channels.json", "--pubkey", pub}, env);
        REQUIRE_MESSAGE((ver.code == 0 && ver.out.contains("serial 4")), qPrintable(ver.out + ver.err));
        // a tampered document does not verify
        REQUIRE(writeFile(f.root + "/pol/channels.json", f.gh.fileData("acme", "policy", "channels.json") + " "));
        UPDRAFT_COMPARE(runCtl({"verify", f.root + "/pol/channels.json", "--pubkey", pub}, env).code, 1);

        // local (offline) mode: edit a file, then `show`
        const QString local = f.root + "/local/channels.json";
        QDir().mkpath(f.root + "/local");
        auto lp = runCtl({"policy", "promote", "acme-app", "3.0.0", "--file", local, "--key", keyPrefix + ".key"}, env);
        REQUIRE_MESSAGE(lp.code == 0, qPrintable(lp.err));
        REQUIRE(QFileInfo::exists(local + ".sig"));
        REQUIRE(runCtl({"policy", "show", "--file", local}, env).out.contains("3.0.0"));
    }
    void deltaTravelsFromTheCliToTheAgent()
    {
        Fixture f;
        REQUIRE(f.init());
        QString why;
        QByteArray big(200'000, Qt::Uninitialized);
        QRandomGenerator rng(9);
        for (char &c : big) c = char(rng.bounded(256u));
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}, {"big.bin", big}}, &why);
        const auto v2 = f.makePackage("2.0.0", {{"app.txt", "two"}, {"big.bin", big}}, &why);
        REQUIRE_MESSAGE((!v1.pkg.isEmpty() && !v2.pkg.isEmpty()), qPrintable(why));
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("GITHUB_TOKEN", "t0k");
        f.gh.requiredToken = "t0k";
        const QStringList common = {"--api", f.gh.baseUrl().toString()};
        const QString keyPrefix = f.root + "/signing";
        UPDRAFT_COMPARE(runCtl({"keygen", "--out", keyPrefix}, env).code, 0);
        const QString pub = QString::fromUtf8(readAll(keyPrefix + ".pub")).trimmed();

        const auto d = runCtl({"delta", v1.path, v2.path, "-o", f.root + "/d.udelta", "--level", "5"}, env);
        REQUIRE_MESSAGE(d.code == 0, qPrintable(d.err));
        REQUIRE(QFileInfo(f.root + "/d.udelta").size() < v2.pkg.size() / 5);
        // a delta that does not rebuild a package of the release is refused before anything is uploaded
        UPDRAFT_COMPARE(runCtl(QStringList{"release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", "--delta", "1.0.0=" + f.root + "/d.udelta", v1.path} + common, env).code, 1);
        REQUIRE(f.gh.assetNames("acme", "app", "v1.0.0").isEmpty());

        UPDRAFT_COMPARE(runCtl(QStringList{"release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", v1.path} + common, env).code, 0);
        const auto r2 = runCtl(QStringList{"release", "create", "--repo", "acme/app", "--key", keyPrefix + ".key", "--delta", "1.0.0=" + f.root + "/d.udelta", v2.path} + common, env);
        REQUIRE_MESSAGE(r2.code == 0, qPrintable(r2.err));
        REQUIRE(f.gh.assetNames("acme", "app", "v2.0.0").contains("d.udelta"));

        AgentConfig cfg = f.config();
        cfg.publicKey = pub.toUtf8();
        cfg.github.token = "t0k";
        TestEngine e(cfg);
        std::string err;
        REQUIRE(e.start(&err));
        auto promote = [&](const QStringList &a) { return runCtl(QStringList{"policy"} + a + QStringList{"--repo", "acme/policy", "--key", keyPrefix + ".key", "--push"} + common, env); };
        REQUIRE(promote({"promote", "acme-app", "1.0.0"}).code == 0);
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), QStringLiteral("1.0.0"));
        REQUIRE(promote({"promote", "acme-app", "2.0.0"}).code == 0);
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), QStringLiteral("2.0.0"));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("two"));
        bool usedDelta = false;
        for (const auto &v : updraft::QtJson::toQt(e.history(50)).toArray()) usedDelta |= v.toObject().value("message").toString().contains("rebuilt from a delta");
        REQUIRE(usedDelta);
    }
};

UPDRAFT_CASE(TstPublish, vendorInstallersAreDescribedHashedAndSigned)
UPDRAFT_CASE(TstPublish, httpSyncFollowsRedirectsSafely)
UPDRAFT_CASE(TstPublish, promoteRolloutRecallSemantics)
UPDRAFT_CASE(TstPublish, editorRejectsBadInput)
UPDRAFT_CASE(TstPublish, editorPreservesUnknownFieldsAndRecallWarnsAboutPins)
UPDRAFT_CASE(TstPublish, editorWritesScheduleKeysAndOnlyThenMarksTheFormat)
UPDRAFT_CASE(TstPublish, manifestBuilderValidatesAndSigns)
UPDRAFT_CASE(TstPublish, cliPublishesAndTheAgentFollowsPolicy)
UPDRAFT_CASE(TstPublish, deltaTravelsFromTheCliToTheAgent)
