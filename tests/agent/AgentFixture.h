#pragma once
// (shared fixture) M4 exit criteria: publish v1 -> v2 on a fake GitHub, the agent upgrades; recall in the policy -> it downgrades to
// v1 from its package cache; plus the failure modes that matter (bad signatures, replayed policy, corrupt
// packages, failing health checks, crashes mid-install) and the IPC surface.
#include "updraft/core/QtJson.h"
#include "../support/FakeGitHub.h"
#include "updraft/core/QtText.h"
#include "../support/StaticHost.h"
#include "../support/TestUtil.h"
#include "updraft/agent/AgentService.h"
#include "updraft/io/QtNetwork.h"
#include "updraft/io/QtReactor.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/agent/ServiceUnit.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/core/Crypto.h"
#include "updraft/core/Platform.h"
#include "updraft/model/SignedDocument.h"
#include "updraft/package/Delta.h"
#include "updraft/package/Package.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/StateJournalSink.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTimer>
#include <QEventLoop>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>

using namespace updraft;
using namespace updraft::agent;
using updraft::test::readAll;
using updraft::test::writeFile;

namespace agenttest {

struct Published {
    QByteArray pkg;
    QString sha;
    QString asset;
    QString path;   // the .upkg on disk
};

class Fixture {
public:
    test::FakeGitHub gh;
    crypto::KeyPair keys = crypto::generateKeyPair();
    QTemporaryDir dir;
    QString root, state;
    QHash<QString, qint64> pkgAssetId;   // version -> release asset id of the package
    QHash<QString, qint64> deltaAssetId; // version -> asset id of its delta

    bool init()
    {
        if (!gh.start() || !dir.isValid()) return false;
        root = QFileInfo(dir.path()).canonicalFilePath();
        state = root + "/state";
        return true;
    }

    static QString host() { return currentPlatformId(); }

    // Builds a package for `version`; `files` become the payload below bin/.
    Published makePackage(const QString &version, const QMap<QString, QByteArray> &files, QString *why, const QString &platform = {})
    {
        const QString payload = root + "/payload-" + version;
        for (auto it = files.cbegin(); it != files.cend(); ++it)
            if (!writeFile(payload + "/bin/" + it.key(), it.value())) { if (why) *why = "cannot write payload"; return {}; }
        const QString src = QStringLiteral(R"(
Product "acme-app"
Name "Acme"
Version "%1"
InstallDir "$HOME/acme"
Section "Core" CORE /required
  SetOutPath "$INSTDIR"
  File /r "bin"
SectionEnd
)").arg(version);
        uds::CompileOptions co;
        const QString plat = platform.isEmpty() ? host() : platform;
        co.target = *uds::Target::parse(updraft::test::u8(plat));
        co.payloadDir = updraft::test::u8(payload);
        const auto r = uds::compileSource("acme.uds", src.toUtf8(), co);
        if (!r.ok()) { if (why) *why = (r.diagnostics.empty() ? QString() : QString::fromStdString(r.diagnostics.front().toString())); return {}; }
        const QString out = root + "/acme-" + version + (platform.isEmpty() ? QString() : "-" + platform) + ".upkg";
        pkg::PackageInfo info{1, "acme-app", version.toStdString(), QString(plat).toStdString()};
        const auto b = pkg::Package::build((out).toStdString(), info, r.program->dump(), {}, (payload).toStdString());
        if (!b) { if (why) *why = QString::fromStdString(b.error().message); return {}; }
        Published p;
        p.pkg = readAll(out);
        p.sha = crypto::sha256Hex(p.pkg);
        p.asset = QStringLiteral("acme-%1-%2.upkg").arg(version, plat);
        p.path = out;
        return p;
    }

    bool allowDowngrade = false;   // publish with "downgrade_allowed": true
    bool noUndo = false;           // publish with "undo_allowed": false
    QString notes;                 // publish with "notes_md"
    QString staticRoot;            // non-empty: everything published is also written there in the static-host layout

    // Writes one asset into the static layout (through the same writer `release create --to dir:` uses).
    void mirror(const QString &tag, const QString &name, const QByteArray &bytes)
    {
        if (staticRoot.isEmpty()) return;
        const QString tmp = root + "/mirror-tmp-" + name;
        writeFile(tmp, bytes);
        QString err;
        if (std::string e; !StaticLayout::writeRelease(staticRoot.toStdString(), "acme-app", tag.toStdString(), {{name.toStdString(), tmp.toStdString()}}, &e)) qFatal("mirror: %s", e.c_str());
        QFile::remove(tmp);
    }
    int forceAfterHours = -1;      // setPolicy: the stable channel's "force_after_hours"
    int rolloutPct = 100;          // setPolicy: the stable channel's rollout
    QString channelExtra;          // setPolicy: raw JSON members appended to the channel, e.g. ,"install_at":"..."
    QString productExtra;          // setPolicy: raw JSON members appended to the product
    int policyFormat = 0;          // setPolicy: written as "format" when not 0
    // `tamperSha`: publish a manifest whose hash does not match the uploaded bytes.
    void publish(const QString &version, const Published &p, bool tamperSha = false, const QByteArray &signWith = {})
    {
        const QByteArray manifest = QStringLiteral(R"({"product":"acme-app","version":"%1","released":"2026-12-01T10:00:00Z",%6
 "artifacts":[{"platform":"%2","asset":"%3","size":%4,"sha256":"%5"}]})")
                                        .arg(version, host(), p.asset).arg(p.pkg.size()).arg(tamperSha ? QString(64, u'0') : p.sha,
                                             QString(allowDowngrade ? QStringLiteral(R"("downgrade_allowed":true,)") : QString())
                                                 + (noUndo ? QStringLiteral(R"("undo_allowed":false,)") : QString())
                                                 + (notes.isEmpty() ? QString() : QStringLiteral("\"notes_md\":%1,").arg(QString::fromUtf8(QJsonDocument(QJsonArray{notes}).toJson(QJsonDocument::Compact)).mid(1).chopped(1)))).toUtf8();
        const QString tag = "v" + version;
        pkgAssetId[version] = gh.addAsset("acme", "app", tag, p.asset, p.pkg);
        gh.addAsset("acme", "app", tag, "manifest.json", manifest);
        gh.addAsset("acme", "app", tag, "manifest.json.sig", QtBytes::fromStd(SignedDocument::sign(QtBytes::view(manifest), QtBytes::view(signWith.isEmpty() ? keys.secretKey : signWith))));
        mirror(tag, p.asset, p.pkg);
        mirror(tag, "manifest.json", manifest);
        mirror(tag, "manifest.json.sig", QtBytes::fromStd(SignedDocument::sign(QtBytes::view(manifest), QtBytes::view(signWith.isEmpty() ? keys.secretKey : signWith))));
    }

    // Like publish(), plus a delta from `fromVersion`. `uploaded` are the bytes served for the asset (differs from the
    // file the manifest hashes when a test wants a damaged download).
    bool publishWithDelta(const QString &version, const Published &p, const QString &fromVersion, const QString &deltaFile, const QByteArray &uploaded = {})
    {
        const QByteArray delta = readAll(deltaFile);
        if (delta.isEmpty()) return false;
        const QString deltaAsset = QStringLiteral("acme-%1-from-%2.udelta").arg(version, fromVersion);
        const QByteArray manifest = QStringLiteral(R"({"product":"acme-app","version":"%1","released":"2026-12-01T10:00:00Z",
 "artifacts":[{"platform":"%2","asset":"%3","size":%4,"sha256":"%5",
   "delta_from":[{"version":"%6","asset":"%7","size":%8,"sha256":"%9"}]}]})")
                                        .arg(version, host(), p.asset).arg(p.pkg.size()).arg(p.sha, fromVersion, deltaAsset).arg(delta.size()).arg(crypto::sha256Hex(delta)).toUtf8();
        const QString tag = "v" + version;
        pkgAssetId[version] = gh.addAsset("acme", "app", tag, p.asset, p.pkg);
        deltaAssetId[version] = gh.addAsset("acme", "app", tag, deltaAsset, uploaded.isEmpty() ? delta : uploaded);
        gh.addAsset("acme", "app", tag, "manifest.json", manifest);
        gh.addAsset("acme", "app", tag, "manifest.json.sig", QtBytes::fromStd(SignedDocument::sign(QtBytes::view(manifest), QtBytes::view(keys.secretKey))));
        mirror(tag, p.asset, p.pkg);
        mirror(tag, deltaAsset, uploaded.isEmpty() ? delta : uploaded);
        mirror(tag, "manifest.json", manifest);
        mirror(tag, "manifest.json.sig", QtBytes::fromStd(SignedDocument::sign(QtBytes::view(manifest), QtBytes::view(keys.secretKey))));
        return true;
    }

    void setPolicy(qint64 serial, const QString &stable, const QString &previous = {}, const QStringList &recalled = {}, const QByteArray &signWith = {})
    {
        QString rec;
        for (const QString &r : recalled) rec += (rec.isEmpty() ? "" : ",") + QStringLiteral("\"%1\"").arg(r);
        const QString extra = (previous.isEmpty() ? QString() : QStringLiteral(",\"previous\":\"%1\"").arg(previous))
                              + (forceAfterHours < 0 ? QString() : QStringLiteral(",\"force_after_hours\":%1").arg(forceAfterHours)) + channelExtra;
        const QByteArray policy = QStringLiteral(R"({"serial":%1,%6"products":{"acme-app":{"channels":{"stable":{"version":"%2","rollout_pct":%5%3}},"recalled":[%4]%7}}})")
                                      .arg(serial).arg(stable, extra, rec).arg(rolloutPct).arg(policyFormat ? QStringLiteral("\"format\":%1,").arg(policyFormat) : QString(), productExtra.isEmpty() ? QString() : "," + productExtra).toUtf8();
        gh.setFile("acme", "policy", "channels.json", policy);
        gh.setFile("acme", "policy", "channels.json.sig", QtBytes::fromStd(SignedDocument::sign(QtBytes::view(policy), QtBytes::view(signWith.isEmpty() ? keys.secretKey : signWith))));
        if (!staticRoot.isEmpty()) {
            writeFile(staticRoot + "/channels.json", policy);
            writeFile(staticRoot + "/channels.json.sig", QtBytes::fromStd(SignedDocument::sign(QtBytes::view(policy), QtBytes::view(signWith.isEmpty() ? keys.secretKey : signWith))));
        }
    }

    AgentConfig config(const QStringList &health = {}) const
    {
        AgentConfig c;
        c.stateDir = state.toStdString();
        c.scope = Scope::User;
        c.policyRepo = RepoRef::parse("acme/policy");
        c.publicKey = keys.publicKey.toBase64().toStdString();
        c.machineId = "machine-1";
        c.platform = host().toStdString();
        c.github.apiBase = gh.baseUrl().toString().toStdString();
        c.github.token = "tok";
        c.startupDelayMs = 3'600'000;   // tests drive checks explicitly
        c.checkIntervalMinutes = 600;
        c.system = uds::SystemContext::sandbox((root + "/sys").toStdString());
        c.system.home = (root + "/home").toStdString();
        ProductConfig p;
        p.name = "acme-app";
        p.repo = RepoRef::parse("acme/app");
        for (const QString &h : health) p.healthCheck.push_back(h.toStdString());
        c.products.push_back(p);
        c.ipcName = QStringLiteral("updraft-test-%1-%2").arg(QCoreApplication::applicationPid()).arg(reinterpret_cast<quintptr>(this) & 0xffff).toStdString();
        return c;
    }

    QString installed(StateDb &db) const { return QString::fromStdString(db.product("acme-app").value_or(ProductRecord{}).installedVersion); }
    QString instDir() const { return root + "/home/acme"; }
};

// The engine's events as a QSignalSpy kept them: each entry is {name, params}.
// An AgentEngine (or AgentService) on a network stack of its own, as the apps give them one: the stack is built first
// and goes last, with the config's proxy. UPDRAFT_TEST_HTTP=curl runs it on the curl client (on this Qt loop) instead of
// Qt's, so one suite checks both.
struct TestNetwork {
    explicit TestNetwork(const updraft::agent::AgentConfig &config)
    {
        if (const auto px = updraft::agent::AgentService::proxyFor(config)) {
            net.setProxy(*px);
            if (curl) curl->setProxy(*px);
        }
    }
    updraft::io::QtNetwork net;
    updraft::io::QtReactor reactor;
    std::unique_ptr<updraft::io::CurlHttpClient> curl =
        qgetenv("UPDRAFT_TEST_HTTP") == "curl" ? std::make_unique<updraft::io::CurlHttpClient>(reactor) : nullptr;
    updraft::io::HttpClient &http() { return curl ? *curl : net.http(); }
};
class TestService : private TestNetwork, public updraft::agent::AgentService {
public:
    explicit TestService(updraft::agent::AgentConfig config)
        : TestNetwork(config), AgentService(std::move(config), updraft::agent::ServiceIo{reactor, http(), {}}) {}
};
class TestEngine : private TestNetwork, public updraft::agent::AgentEngine {
public:
    explicit TestEngine(updraft::agent::AgentConfig config)
        : TestNetwork(config), AgentEngine(std::move(config), updraft::agent::AgentIo{http(), net.scheduler(), {}}) {}
};

class EventSpy : public QList<QVariantList> {
public:
    explicit EventSpy(AgentEngine &e) : m_e(e)
    {
        m_id = e.addEventListener([this](const std::string &name, const updraft::base::Json &p) {
            append({QString::fromStdString(name), updraft::QtJson::toQt(p).toObject()});
        });
    }
    ~EventSpy() { m_e.removeListener(m_id); }
    EventSpy(const EventSpy &) = delete;
    EventSpy &operator=(const EventSpy &) = delete;
    bool contains(const QString &name) const
    {
        return std::any_of(begin(), end(), [&](const QVariantList &a) { return a.at(0).toString() == name; });
    }

private:
    AgentEngine &m_e;
    int m_id = 0;
};

bool runUntilIdle(AgentEngine &e, int timeoutMs = 30000)
{
    bool idle = false;
    QEventLoop loop;   // runs events without pausing between them, as QSignalSpy::wait did
    const int id = e.addIdleListener([&] { idle = true; loop.quit(); });
    e.checkNow();
    if (!idle) {
        QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
        loop.exec();
    }
    e.removeListener(id);
    return idle || !e.busy();
}

} // namespace agenttest
using namespace agenttest;
