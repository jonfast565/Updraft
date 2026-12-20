// The agent against a static host (an HTTPS folder or bucket) and a file: mirror instead of GitHub: the same signed
// policy and manifests, the same verification, a different place for the bytes.
#include "updraft/core/QtJson.h"
#include "../../agent/AgentFixture.h"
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

};

UPDRAFT_CASE(TstSource, assetUrlsEncodeLikeQUrl)
UPDRAFT_CASE(TstSource, publisherAndAgentAgreeOnTheLayout)
