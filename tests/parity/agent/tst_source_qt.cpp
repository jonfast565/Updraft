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







};

UPDRAFT_CASE(TstSource, assetUrlsEncodeLikeQUrl)
