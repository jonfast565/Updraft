// The agent against a static host (an HTTPS folder or bucket) and a file: mirror instead of GitHub: the same signed
// policy and manifests, the same verification, a different place for the bytes.
#include "../../gui/support/QtKeys.h"
#include "../../gui/support/QtTestUtil.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "updraft/github/StaticLayout.h"
#include "updraft/io/QtHttpClient.h"
#include "updraft/qt_convert/QtJson.h"

#include <QDir>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QObject>
#include <QProcess>
#include <QUrl>

using namespace updraft;

class TstSource : public QObject
{
public:
    // The URLs agents request must not change with the port: compared with what QUrl built before.
    void assetUrlsEncodeLikeQUrl()
    {
        const auto qt = [](const QUrl& base, const QString& product, const QString& tag, const QString& name)
        {
            QUrl url = base;

            if (!url.path().endsWith(u'/'))
            {
                url.setPath(url.path() + u'/');
            }

            QUrl rel;

            rel.setPath(QStringLiteral("releases/%1/%2/%3").arg(product, tag, name));
            return url.resolved(rel).toEncoded().toStdString();
        };

        for (const char* name :
             { "Acme 1.0.upkg", "Café ☕.upkg", "a+b=c;d,e!f$g&h'i(j)k*l.zip", "x@y:z~_-.bin", "q\"<>{}|^`[].pkg" })
        {
            for (const char* base : { "https://cdn.example/acme", "https://cdn.example/a%20b/", "file:///srv/mirror" })
            {
                const std::string ours = StaticLayout::assetUrl(base, "acme-app", "v1.0 beta", name);
                const std::string want = qt(QUrl::fromEncoded(base), "acme-app", "v1.0 beta", QString::fromUtf8(name));

                // Qt before 6.11 (6.8 here) left '[' and ']' bare in a path, which RFC 3986 reserves; ours encodes them
                // as 6.11 does
                if (want.find('[') != std::string::npos)
                {
                    continue;
                }

                UPDRAFT_COMPARE(QString::fromStdString(ours), QString::fromStdString(want));
            }
        }
    }
};

UPDRAFT_CASE(TstSource, assetUrlsEncodeLikeQUrl)
