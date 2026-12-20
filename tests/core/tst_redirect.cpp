#include "updraft/core/Redirect.h"

#include "Test.h"
#include <QtCore>

using namespace updraft::net;

class TstRedirect : public QObject {
public:
    void origins()
    {
        REQUIRE(sameOrigin(QUrl("https://API.github.com/a"), QUrl("https://api.github.com:443/b")));
        REQUIRE(!sameOrigin(QUrl("https://api.github.com"), QUrl("https://api.github.com:8443")));
        REQUIRE(!sameOrigin(QUrl("https://api.github.com"), QUrl("http://api.github.com")));
        REQUIRE(!sameOrigin(QUrl("https://api.github.com"), QUrl("https://objects.githubusercontent.com")));
    }

    void decisions_data()
    {
        ::updraft::test::Rows::column("from");
        ::updraft::test::Rows::column("location");
        ::updraft::test::Rows::column("allowed");
        ::updraft::test::Rows::column("strip");
        const QString api = "https://api.github.com/repos/o/r/releases/assets/1";
        ::updraft::test::Rows::newRow("same origin relative") << static_cast<QString>(api) << static_cast<QByteArray>(QByteArray("/other")) << static_cast<bool>(true) << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("cross origin strips") << static_cast<QString>(api) << static_cast<QByteArray>(QByteArray("https://objects.githubusercontent.com/x?sig=1")) << static_cast<bool>(true) << static_cast<bool>(true);
        ::updraft::test::Rows::newRow("other port strips") << static_cast<QString>(api) << static_cast<QByteArray>(QByteArray("https://api.github.com:8443/x")) << static_cast<bool>(true) << static_cast<bool>(true);
        ::updraft::test::Rows::newRow("https->http refused") << static_cast<QString>(api) << static_cast<QByteArray>(QByteArray("http://api.github.com/x")) << static_cast<bool>(false) << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("file refused") << static_cast<QString>("http://127.0.0.1:1/x") << static_cast<QByteArray>(QByteArray("file:///etc/passwd")) << static_cast<bool>(false) << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("ftp refused") << static_cast<QString>(api) << static_cast<QByteArray>(QByteArray("ftp://example.com/x")) << static_cast<bool>(false) << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("empty refused") << static_cast<QString>(api) << static_cast<QByteArray>(QByteArray()) << static_cast<bool>(false) << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("http->https ok") << static_cast<QString>("http://127.0.0.1:1/x") << static_cast<QByteArray>(QByteArray("https://127.0.0.1:1/x")) << static_cast<bool>(true) << static_cast<bool>(true);
    }
    void decisions()
    {
        UPDRAFT_FETCH(QString, from);
        UPDRAFT_FETCH(QByteArray, location);
        UPDRAFT_FETCH(bool, allowed);
        UPDRAFT_FETCH(bool, strip);
        const auto d = checkRedirect(QUrl(from), QUrl(from), location);
        UPDRAFT_COMPARE(d.allowed, allowed);
        if (allowed)
            UPDRAFT_COMPARE(d.stripAuth, strip);
        else
            REQUIRE(!d.reason.isEmpty());
    }

    void chainComparesAgainstOriginNotPreviousHop()
    {
        // api -> storage -> back to api: auth stays stripped decision is per hop vs the *origin*.
        const QUrl origin("https://api.github.com/a");
        const auto d = checkRedirect(origin, QUrl("https://storage.example/b"), "https://storage.example/c");
        REQUIRE(d.allowed);
        REQUIRE(d.stripAuth);
    }
};

UPDRAFT_CASE(TstRedirect, origins)
UPDRAFT_DATA_CASE(TstRedirect, decisions)
UPDRAFT_CASE(TstRedirect, chainComparesAgainstOriginNotPreviousHop)
