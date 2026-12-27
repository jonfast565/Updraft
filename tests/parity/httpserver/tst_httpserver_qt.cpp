#include "updraft/base/Url.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver_qt/QtTransport.h"
#include "updraft/tls_openssl/OpenSsl.h"

#include <QSslSocket>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrl>
#include <QUrlQuery>
#include "Test.h"
#include <QtCore>

#include <mutex>
#include <thread>

using updraft::http::HttpServer;
using updraft::http::Query;
using updraft::http::Request;
using updraft::http::ResponderPtr;

namespace
{

} // namespace

class TstHttpServer : public QObject
{
    // Every server test runs on the std transport and on the Qt one, which serves HTTPS until both are std.
    static void transports()
    {
        ::updraft::test::Rows::column("qt");
        ::updraft::test::Rows::newRow("std") << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("qt") << static_cast<bool>(true);
    }

public:
    void initTestCase_data() { transports(); }

    // The fleet server reads ?product=, ?channel= and ?history= as Qt's QUrlQuery (FullyDecoded) did: '+' is not a space.
    void queryDecodesLikeQt()
    {
        for (const char* raw :
             {
                 "product=a+b", "product=a%2Bb", "product=caf%C3%A9&channel=beta", "channel=x&product=", "product",
                 "product=1&product=2", "a=%zz&product=%41%42", "product=%2", "&&product=x&&", "pro%64uct=y"
             })
        {
            const QUrlQuery qt(QString::fromUtf8(raw));
            const Query q = Query::parse(raw);
            for (const char* name : { "product", "channel", "a" })
            {
                UPDRAFT_COMPARE(QString::fromStdString(q.value(name)),
                                qt.queryItemValue(QString::fromLatin1(name), QUrl::FullyDecoded));
            }
        }
    }

    void pathDecodesLikeQt()
    {
        for (const char* raw : { "/admin/fleet", "/a%20b", "/%2Fx", "/caf%C3%A9" })
        {
            UPDRAFT_COMPARE(QString::fromStdString(updraft::base::Url::percentDecode(raw)),
                            QUrl::fromPercentEncoding(raw));
        }

        // A broken escape stays as written (Qt turned "%zz" into a NUL byte); no route has either, so both answer 404.
        for (const char* raw : { "/%zz", "/x%", "/x%4", "/%g1" })
        {
            UPDRAFT_COMPARE(updraft::base::Url::percentDecode(raw), std::string(raw));
        }
    }
};

UPDRAFT_CASE(TstHttpServer, queryDecodesLikeQt)
UPDRAFT_CASE(TstHttpServer, pathDecodesLikeQt)
