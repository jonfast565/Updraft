// The agent against a static host (an HTTPS folder or bucket) and a file: mirror instead of GitHub: the same signed
// policy and manifests, the same verification, a different place for the bytes.
#include "updraft/core/QtJson.h"
#include "AgentFixture.h"
#include "updraft/core/Result.h"

#include "updraft/io/QtHttpClient.h"

#include <QDir>
#include <QNetworkAccessManager>
#include <QJsonArray>
#include <QProcess>

using namespace updraft;
using namespace updraft::agent;
using namespace agenttest;
using updraft::test::StaticHost;

namespace {
const std::string kJson0 = R"({"public_key":"k","source":{"kind":"https","url":"https://cdn.example/acme/","authorization":"Bearer t"},"products":[{"name":"acme-app"}]})";
const std::string kJson1 = R"({"public_key":"k","source":{"kind":"https","url":"file:///srv/mirror/"},"products":[{"name":"acme-app"}]})";
const std::string kJson2 = R"({"public_key":"k","source":{"kind":"https","url":"http://cdn.example/"},"products":[]})";
const std::string kJson3 = R"({"public_key":"k","source":{"kind":"https","url":"https://cdn.example/?sig=x"},"products":[]})";
const std::string kJson4 = R"({"public_key":"k","source":{"kind":"ftp","url":"https://x/"}})";
const std::string kJson5 = R"({"public_key":"k","source":{"kind":"https","url":"https://x/"},"products":[{"name":"a/b"}]})";
const std::string kJson6 = R"({"public_key":"k","products":[]})";
const std::string kJson8 = R"({"public_key":"k","source":{"kind":"https","url":"https://user:pw@cdn.example/"},"products":[]})";
const std::string kJson9 = R"({"public_key":"k","policy_repo":"a/p","products":[],"report":{"url":"https://agent:pw@fleet.example/v1/report"}})";
const std::string kJson10 = R"({"public_key":"k","policy_repo":"a/p","products":[],"report":{"url":"https://fleet.example/v1/report","token":"t"}})";
const QByteArray kJson7 = R"({"tag":"v1.0.0","assets":[{"name":"../../../channels.json","size":1},{"name":"manifest.json","size":1}]})";
} // namespace

class TstSource : public QObject {

    static AgentConfig staticConfig(const Fixture &f, const QUrl &base, const QByteArray &auth = {})
    {
        AgentConfig c = f.config();
        c.source.kind = "https";
        c.source.url = base.toString().toStdString();
        c.source.authorization = auth.toStdString();
        c.policyRepo = {};
        c.products[0].repo = {};
        return c;
    }

public:
    void layoutNamesAreChecked()
    {
        REQUIRE(StaticLayout::validSegment("acme-app"));
        REQUIRE(StaticLayout::validSegment("v1.2.3"));
        REQUIRE(StaticLayout::validSegment("Acme Notes 2.0.upkg"));
        REQUIRE(StaticLayout::validSegment("Café ☕.upkg"));
        for (const char *bad : {"", ".", "..", "a/b", "a\\b", "x?y", "x#y", "%2e%2e", "a..b", "\n", "\x7f", "\xff\xfe"})
            REQUIRE_MESSAGE(!StaticLayout::validSegment(bad), bad);
        // 200 UTF-16 units, not 200 bytes: 200 two-byte letters still fit, 201 do not
        std::string e200;
        for (int i = 0; i < 200; ++i) e200 += "é";
        REQUIRE(StaticLayout::validSegment(e200));
        REQUIRE(!StaticLayout::validSegment(e200 + "é"));
        REQUIRE(!StaticLayout::validSegment(std::string(201, 'a')));
        UPDRAFT_COMPARE(StaticLayout::assetUrl("https://cdn.example/acme/", "a", "t", "n"), std::string("https://cdn.example/acme/releases/a/t/n"));
        UPDRAFT_COMPARE(StaticLayout::assetUrl("https://cdn.example/acme?x=1#f", "a", "t", "n"), std::string("https://cdn.example/acme/releases/a/t/n"));
        UPDRAFT_COMPARE(StaticLayout::assetUrl("file:///srv/mirror", "a", "t", "n"), std::string("file:///srv/mirror/releases/a/t/n"));
    }

    // The URLs agents request must not change with the port: compared with what QUrl built before.
    void assetUrlsEncodeLikeQUrl()
    {
        const auto qt = [](const QUrl &base, const QString &product, const QString &tag, const QString &name) {
            QUrl b = base;
            if (!b.path().endsWith(u'/')) b.setPath(b.path() + u'/');
            QUrl rel;
            rel.setPath(QStringLiteral("releases/%1/%2/%3").arg(product, tag, name));
            return b.resolved(rel).toEncoded().toStdString();
        };
        for (const char *name : {"Acme 1.0.upkg", "Café ☕.upkg", "a+b=c;d,e!f$g&h'i(j)k*l.zip", "x@y:z~_-.bin", "q\"<>{}|^`[].pkg"}) {
            for (const char *base : {"https://cdn.example/acme", "https://cdn.example/a%20b/", "file:///srv/mirror"}) {
                const std::string ours = StaticLayout::assetUrl(base, "acme-app", "v1.0 beta", name);
                UPDRAFT_COMPARE(QString::fromStdString(ours), QString::fromStdString(qt(QUrl::fromEncoded(base), "acme-app", "v1.0 beta", QString::fromUtf8(name))));
            }
        }
    }

    // The static host's credentials go to its own origin (scheme, host and port) only, and it fetches assets under its
    // own folder only, comparing encoded paths.
    void staticHostScopesCredentialsAndAssets()
    {
        QNetworkAccessManager nam;
        io::QtHttpClient http(&nam);
        const auto src = ReleaseSource::staticHost("https://cdn.example/a%20b/", "Bearer t", http);
        UPDRAFT_COMPARE(src->downloadRequest("https://cdn.example/a%20b/x").header("Authorization"), std::string("Bearer t"));
        UPDRAFT_COMPARE(src->downloadRequest("https://other.example/a%20b/x").header("Authorization"), std::string());
        UPDRAFT_COMPARE(src->downloadRequest("http://cdn.example/a%20b/x").header("Authorization"), std::string());
        UPDRAFT_COMPARE(src->downloadRequest("https://cdn.example:8443/a%20b/x").header("Authorization"), std::string());
        for (const char *url : {"https://cdn.example/other/x", "https://cdn.example/a b/x", "https://evil.example/a%20b/x"}) {
            ReleaseAsset a;
            a.name = "x";
            a.apiUrl = url;
            std::optional<base::Result<std::string>> got;
            src->fetchAsset(a, [&](base::Result<std::string> r) { got.emplace(std::move(r)); });
            REQUIRE_MESSAGE((got && !got->ok()), url);   // refused before any request
            REQUIRE_MESSAGE(got->error().message.find("not on the update server") != std::string::npos, url);
        }
    }

    void configNeedsAnHttpsSource()
    {
        std::string err;
        const auto ok = AgentConfig::fromJson(kJson0, &err);
        REQUIRE_MESSAGE(ok, err.c_str());
        UPDRAFT_COMPARE(ok->source.url, std::string("https://cdn.example/acme/"));
        REQUIRE(AgentConfig::fromJson(kJson1, &err));
        REQUIRE(!AgentConfig::fromJson(kJson2, &err));
        REQUIRE(base::Text::contains(err, "https"));
        REQUIRE(!AgentConfig::fromJson(kJson3, &err));
        REQUIRE(!AgentConfig::fromJson(kJson4, &err));
        REQUIRE(!AgentConfig::fromJson(kJson5, &err));
        REQUIRE(!AgentConfig::fromJson(kJson6, &err));   // GitHub (the default) still needs policy_repo
        // credentials never go in a URL (status shows the source to anyone): only in authorization / token
        REQUIRE(!AgentConfig::fromJson(kJson8, &err));
        REQUIRE_MESSAGE(base::Text::contains(err, "authorization"), err.c_str());
        REQUIRE(!AgentConfig::fromJson(kJson9, &err));
        REQUIRE_MESSAGE(base::Text::contains(err, "report.token"), err.c_str());
        REQUIRE_MESSAGE(AgentConfig::fromJson(kJson10, &err), err.c_str());
    }

    // install -> upgrade by delta -> recall, served by a static host; the policy check uses ETags
    void agentUpdatesFromAStaticHost()
    {
        Fixture f;
        REQUIRE(f.init());
        f.staticRoot = f.root + "/www";
        StaticHost host(f.staticRoot);
        REQUIRE(host.start());
        QString why; std::string err;
        QByteArray big(200'000, Qt::Uninitialized);
        QRandomGenerator rng(7);
        for (char &c : big) c = char(rng.bounded(256u));
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}, {"big.bin", big}}, &why);
        const auto v2 = f.makePackage("2.0.0", {{"app.txt", "two"}, {"big.bin", big}}, &why);
        REQUIRE_MESSAGE((!v1.pkg.isEmpty() && !v2.pkg.isEmpty()), qPrintable(why));
        f.publish("1.0.0", v1);
        REQUIRE(pkg::Delta::make(QString(v1.path).toStdString(), QString(v2.path).toStdString(), QString(f.root + "/d12.udelta").toStdString(), 5).ok());
        REQUIRE(f.publishWithDelta("2.0.0", v2, "1.0.0", f.root + "/d12.udelta"));
        f.setPolicy(1, "1.0.0");

        TestEngine e(staticConfig(f, host.baseUrl()));
        REQUIRE_MESSAGE(e.start(&err), err.c_str());
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), QString("1.0.0"));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("one"));
        UPDRAFT_COMPARE(f.gh.requests.size(), 0);   // GitHub never asked

        // nothing changed: the policy comes back as 304
        const int before = host.requests.size();
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(host.requests.size(), before + 1);
        REQUIRE(!host.requests.last().headers.value("if-none-match").isEmpty());

        f.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), QString("2.0.0"));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("two"));
        UPDRAFT_COMPARE(host.requestsMatching(QByteArray("/releases/acme-app/v2.0.0/") + v2.asset.toUtf8()).size(), 0);   // only the delta was fetched
        REQUIRE(host.requestsMatching(".udelta").size() > 0);

        f.setPolicy(3, "1.0.0", {}, {"2.0.0"});
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), QString("1.0.0"));
        REQUIRE(updraft::QtJson::toQt(e.status()).toObject().value("lastCheckError").toString().isEmpty());

        // a server hiccup fails one check; the next one works
        host.failNext = 1;
        f.setPolicy(4, "2.0.0");
        REQUIRE(runUntilIdle(e));
        REQUIRE_MESSAGE(updraft::QtJson::toQt(e.status()).toObject().value("lastCheckError").toString().contains("503"), qPrintable(updraft::QtJson::toQt(e.status()).toObject().value("lastCheckError").toString()));
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), QString("2.0.0"));
    }

    // The unsigned parts (index.json, the files themselves) can be tampered with: that only ever ends in a failed
    // verification, never in installing something else or fetching from elsewhere.
    void tamperedFilesOnTheHostAreRejected()
    {
        Fixture f;
        REQUIRE(f.init());
        f.staticRoot = f.root + "/www";
        StaticHost host(f.staticRoot);
        REQUIRE(host.start());
        QString why; std::string err;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0");
        const QString dir = f.staticRoot + "/releases/acme-app/v1.0.0/";

        QByteArray pkgBytes = v1.pkg;
        pkgBytes[pkgBytes.size() / 2] = char(pkgBytes[pkgBytes.size() / 2] ^ 0x55);   // same size, different bytes
        REQUIRE(writeFile(dir + v1.asset, pkgBytes));
        TestEngine e(staticConfig(f, host.baseUrl()));
        REQUIRE(e.start(&err));
        EventSpy events(e);
        REQUIRE(runUntilIdle(e));
        REQUIRE(f.installed(e.db()).isEmpty());
        QString error;
        for (const auto &a : events) if (a.at(0).toString() == "jobFinished") error = a.at(1).toJsonObject().value("error").toString();
        REQUIRE_MESSAGE((error.contains("hash", Qt::CaseInsensitive) || error.contains("sha", Qt::CaseInsensitive)), qPrintable(error));

        // an index that points outside the release folder is refused before anything is fetched
        REQUIRE(writeFile(dir + "index.json", kJson7));
        REQUIRE(e.install("acme-app", "1.0.0", &err));
        UPDRAFT_TRY(!e.busy(), 30000);
        REQUIRE(QString::fromStdString(e.db().recentJobs(1).at(0).error).contains("invalid asset name"));

        // a manifest that is not the signed one
        REQUIRE(StaticLayout::writeRelease(f.staticRoot.toStdString(), "acme-app", "v1.0.0", {}, nullptr));   // rebuilds a clean index
        REQUIRE(writeFile(dir + "index.json", QByteArray::fromStdString(StaticLayout::indexJson("v1.0.0", {{"manifest.json", 10}, {"manifest.json.sig", 10}, {v1.asset.toStdString(), v1.pkg.size()}}))));
        REQUIRE(writeFile(dir + "manifest.json", QByteArray(readAll(dir + "manifest.json")).replace("acme-app", "acme-ap2")));
        REQUIRE(e.install("acme-app", "1.0.0", &err));
        UPDRAFT_TRY(!e.busy(), 30000);
        REQUIRE_MESSAGE(e.db().recentJobs(1).at(0).error.find("signature") != std::string::npos, e.db().recentJobs(1).at(0).error.c_str());
        REQUIRE(f.installed(e.db()).isEmpty());
    }

    // The Authorization header goes to the update server only: a package served from another origin (a CDN redirect)
    // is fetched without it.
    void credentialsStayOnTheUpdateServer()
    {
        Fixture f;
        REQUIRE(f.init());
        f.staticRoot = f.root + "/www";
        StaticHost host(f.staticRoot), cdn(f.staticRoot);
        REQUIRE((host.start() && cdn.start()));
        QUrl cdnBase = cdn.baseUrl();
        cdnBase.setHost("localhost");   // another origin (same machine)
        host.redirectSuffix = ".upkg";
        host.redirectTo = cdnBase;
        QString why; std::string err;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0");
        TestEngine e(staticConfig(f, host.baseUrl(), "Bearer s3cret"));
        REQUIRE(e.start(&err));
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), QString("1.0.0"));
        REQUIRE(!host.requests.isEmpty());
        for (const auto &r : host.requests) UPDRAFT_COMPARE(r.headers.value("authorization"), QByteArray("Bearer s3cret"));
        REQUIRE(!cdn.requestsMatching(".upkg").isEmpty());
        for (const auto &r : cdn.requests) REQUIRE_MESSAGE(!r.headers.contains("authorization"), r.target.constData());
        REQUIRE(!QJsonDocument(updraft::QtJson::toQt(e.status()).toObject()).toJson().contains("s3cret"));
    }

    // What the publisher writes is what the agent reads: updraftctl release create --to dir: + policy promote --file,
    // then an agent pointed at that folder installs it.
    void publisherAndAgentAgreeOnTheLayout()
    {
        Fixture f;
        REQUIRE(f.init());
        QString why; std::string err;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "published"}}, &why);
        REQUIRE_MESSAGE(!v1.pkg.isEmpty(), qPrintable(why));
        REQUIRE(writeFile(f.root + "/pub.key", crypto::toBase64(f.keys.secretKey).toUtf8()));
        const QString www = f.root + "/www";
        const auto ctl = [](const QStringList &args) {
            QProcess p;
            p.start(UPDRAFTCTL_EXE, args);
            p.waitForFinished(60000);
            return std::pair{p.exitCode(), QString::fromUtf8(p.readAllStandardOutput() + p.readAllStandardError())};
        };
        auto r = ctl({"release", "create", "--to", "dir:" + www, "--key", f.root + "/pub.key", v1.path});
        REQUIRE_MESSAGE(r.first == 0, qPrintable(r.second));
        r = ctl({"policy", "promote", "acme-app", "1.0.0", "--file", www + "/channels.json", "--channel", "stable", "--key", f.root + "/pub.key"});
        REQUIRE_MESSAGE(r.first == 0, qPrintable(r.second));
        TestEngine e(staticConfig(f, QUrl::fromLocalFile(www)));
        REQUIRE(e.start(&err));
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), QString("1.0.0"));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("published"));
    }

    // An air-gapped mirror: a folder (a USB stick, a network share) given as file:///
    void agentUpdatesFromAFileMirror()
    {
        Fixture f;
        REQUIRE(f.init());
        f.staticRoot = f.root + "/mirror";
        QString why; std::string err;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        const auto v2 = f.makePackage("2.0.0", {{"app.txt", "two"}}, &why);
        f.publish("1.0.0", v1);
        f.publish("2.0.0", v2);
        f.setPolicy(1, "1.0.0");
        TestEngine e(staticConfig(f, QUrl::fromLocalFile(f.staticRoot + "/")));
        REQUIRE(e.start(&err));
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), QString("1.0.0"));
        f.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), QString("2.0.0"));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), QByteArray("two"));
        // a release missing from the mirror is a clear error
        REQUIRE(e.install("acme-app", "9.9.9", &err));
        UPDRAFT_TRY(!e.busy(), 30000);
        REQUIRE_MESSAGE(e.db().recentJobs(1).at(0).error.find("not found") != std::string::npos, e.db().recentJobs(1).at(0).error.c_str());
    }
};

UPDRAFT_CASE(TstSource, layoutNamesAreChecked)
UPDRAFT_CASE(TstSource, assetUrlsEncodeLikeQUrl)
UPDRAFT_CASE(TstSource, staticHostScopesCredentialsAndAssets)
UPDRAFT_CASE(TstSource, configNeedsAnHttpsSource)
UPDRAFT_CASE(TstSource, agentUpdatesFromAStaticHost)
UPDRAFT_CASE(TstSource, tamperedFilesOnTheHostAreRejected)
UPDRAFT_CASE(TstSource, credentialsStayOnTheUpdateServer)
UPDRAFT_CASE(TstSource, publisherAndAgentAgreeOnTheLayout)
UPDRAFT_CASE(TstSource, agentUpdatesFromAFileMirror)
