#include "support/Rows.h"
#include "support/Test.h"
#include "support/Url.h"

#include <string>

class TstRedirect
{
public:
    void origins()
    {
        REQUIRE(::updraft::test::Url::sameOrigin(::updraft::test::Url("https://API.github.com/a"),
                                                 ::updraft::test::Url("https://api.github.com:443/b")));
        REQUIRE(!::updraft::test::Url::sameOrigin(::updraft::test::Url("https://api.github.com"),
                                                  ::updraft::test::Url("https://api.github.com:8443")));
        REQUIRE(!::updraft::test::Url::sameOrigin(::updraft::test::Url("https://api.github.com"),
                                                  ::updraft::test::Url("http://api.github.com")));
        REQUIRE(!::updraft::test::Url::sameOrigin(::updraft::test::Url("https://api.github.com"),
                                                  ::updraft::test::Url("https://objects.githubusercontent.com")));
    }

    void decisions_data()
    {
        ::updraft::test::Rows::column("from");
        ::updraft::test::Rows::column("location");
        ::updraft::test::Rows::column("allowed");
        ::updraft::test::Rows::column("strip");

        const std::string api = "https://api.github.com/repos/o/r/releases/assets/1";

        ::updraft::test::Rows::newRow("same origin relative")
            << static_cast<std::string>(api) << static_cast<std::string>(std::string("/other"))
            << static_cast<bool>(true) << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("cross origin strips")
            << static_cast<std::string>(api)
            << static_cast<std::string>(std::string("https://objects.githubusercontent.com/x?sig=1"))
            << static_cast<bool>(true) << static_cast<bool>(true);
        ::updraft::test::Rows::newRow("other port strips")
            << static_cast<std::string>(api) << static_cast<std::string>(std::string("https://api.github.com:8443/x"))
            << static_cast<bool>(true) << static_cast<bool>(true);
        ::updraft::test::Rows::newRow("https->http refused")
            << static_cast<std::string>(api) << static_cast<std::string>(std::string("http://api.github.com/x"))
            << static_cast<bool>(false) << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("file refused") << static_cast<std::string>("http://127.0.0.1:1/x")
                                                      << static_cast<std::string>(std::string("file:///etc/passwd"))
                                                      << static_cast<bool>(false) << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("ftp refused")
            << static_cast<std::string>(api) << static_cast<std::string>(std::string("ftp://example.com/x"))
            << static_cast<bool>(false) << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("empty refused")
            << static_cast<std::string>(api) << static_cast<std::string>(std::string()) << static_cast<bool>(false)
            << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("http->https ok")
            << static_cast<std::string>("http://127.0.0.1:1/x")
            << static_cast<std::string>(std::string("https://127.0.0.1:1/x")) << static_cast<bool>(true)
            << static_cast<bool>(true);
    }

    void decisions()
    {
        UPDRAFT_FETCH(std::string, from);
        UPDRAFT_FETCH(std::string, location);
        UPDRAFT_FETCH(bool, allowed);
        UPDRAFT_FETCH(bool, strip);

        const auto checked =
            ::updraft::test::Url::checkRedirect(::updraft::test::Url(from), ::updraft::test::Url(from), location);

        UPDRAFT_COMPARE(checked.allowed, allowed);

        if (allowed)
        {
            UPDRAFT_COMPARE(checked.stripAuth, strip);
        }
        else
        {
            REQUIRE(!checked.reason.empty());
        }
    }

    void chainComparesAgainstOriginNotPreviousHop()
    {
        // api -> storage -> back to api: auth stays stripped decision is per hop vs the *origin*.
        const ::updraft::test::Url origin("https://api.github.com/a");
        const auto checked = ::updraft::test::Url::checkRedirect(
            origin, ::updraft::test::Url("https://storage.example/b"), "https://storage.example/c");

        REQUIRE(checked.allowed);
        REQUIRE(checked.stripAuth);
    }
};

UPDRAFT_CASE(TstRedirect, origins)
UPDRAFT_DATA_CASE(TstRedirect, decisions)
UPDRAFT_CASE(TstRedirect, chainComparesAgainstOriginNotPreviousHop)
