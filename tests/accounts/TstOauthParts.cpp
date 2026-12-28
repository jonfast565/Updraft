// The parts of signing in to /mcp (OAuth), without a server: forms, what a client asks for, what it says about itself,
// where such a document may be fetched from, and the grants with their tokens.
#include "support/Test.h"
#include "updraft/accounts/AccountAdmin.h"
#include "updraft/accounts/AuthorizeRequest.h"
#include "updraft/accounts/BoundedFetch.h"
#include "updraft/accounts/ClientGrant.h"
#include "updraft/accounts/ClientGrantStore.h"
#include "updraft/accounts/ClientMetadata.h"
#include "updraft/accounts/OAuthAddress.h"
#include "updraft/accounts/Waiting.h"
#include "updraft/base/FormFields.h"
#include "updraft/base/Json.h"
#include "updraft/base/Url.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"
#include "updraft/io/PublicAddress.h"
#ifdef UPDRAFT_HAVE_POSTGRES
#include "updraft/db_postgres/PostgresDriver.h"
#endif

#include <atomic>
#include <cstdio>
#include <cstdlib>

using namespace updraft;
using namespace updraft::accounts;
using base::FormFields;
using base::Json;

class TstOauthParts
{
    static constexpr const char* kClient = "https://client.example/oauth/client.json";
    static constexpr const char* kIssuer = "https://fleet.example.com:8444";

    static Json document()
    {
        return *Json::parse(
            R"({"client_id":"https://client.example/oauth/client.json","client_name":"Helper","redirect_uris":["http://localhost/callback","http://127.0.0.1/callback",)"
            R"("https://client.example/back?a=1"],"grant_types":["authorization_code","refresh_token"],"response_types":["code"],"token_endpoint_auth_method":"none"})");
    }

    static std::string query(const std::map<std::string, std::string>& change = {}, const std::string& without = {})
    {
        std::map<std::string, std::string> f =
        {
            {
                "response_type",
                "code"
            },
            {
                "client_id",
                kClient
            },
            {
                "redirect_uri",
                "http://127.0.0.1:5000/callback"
            },
            {
                "state",
                "s 1"
            },
            {
                "code_challenge",
                "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"
            },
            {
                "code_challenge_method",
                "S256"
            },
            {
                "resource",
                std::string(kIssuer) + "/mcp"
            },
            {
                "scope",
                "read private"
            }
        };

        for (const auto& [k, v] : change)
        {
            f[k] = v;
        }

        std::string out;

        for (const auto& [k, v] : f)
        {
            if (k != without)
            {
                out += (out.empty() ? "" : "&") + k + "=" + base::Url::percentEncode(v);
            }
        }

        return out;
    }

    static void holdNoToken(const db::Rows& rows, const std::string& access, const std::string& refresh)
    {
        for (const db::Row& row : rows)
        {
            for (std::size_t i = 0; i < row.size(); ++i)
            {
                const std::string text = row.text(i);

                REQUIRE(text.find(access.substr(15)) == std::string::npos);
                REQUIRE((text.size() < 8 || refresh.find(text) == std::string::npos)); // a few letters fit by chance
            }
        }
    }

public:
    void formsAreReadStrictly()
    {
        std::string why;
        const auto fields = FormFields::parse("a=1&b=x+y%2Bz&c=&d&%C3%A9=%E2%82%AC", &why);

        REQUIRE_MESSAGE(fields, why);
        UPDRAFT_COMPARE(fields->value("b"), std::string("x y+z"));
        REQUIRE((fields->has("c") && fields->has("d") && fields->value("é") == "€" && !fields->has("e") &&
                 fields->size() == 5));

        for (const char* bad :
             { "a=1&a=2", "a=%", "a=%2", "a=%zz", "a=%00", "a=%0d%0aSet-Cookie", "a=%ff", "a=\x01", "a=1&%61=2" })
        {
            why.clear();
            REQUIRE_MESSAGE((!FormFields::parse(bad, &why) && !why.empty()), bad);
        }

        std::string many;

        for (int i = 0; i < 65; ++i)
        {
            many += "f" + std::to_string(i) + "=1&";
        }

        REQUIRE(!FormFields::parse(many, &why));
    }

    void addressesOfThisServer()
    {
        UPDRAFT_COMPARE(OAuthAddress::issuer("https://Fleet.example.com:443/"),
                        std::string("https://fleet.example.com"));
        UPDRAFT_COMPARE(OAuthAddress::issuer("https://fleet.example.com:8444"), std::string(kIssuer));
        UPDRAFT_COMPARE(OAuthAddress::issuer("http://127.0.0.1:8444"), std::string("http://127.0.0.1:8444"));

        for (const char* bad :
        {
            "", "fleet.example.com", "http://fleet.example.com", "https://fleet.example.com/x",
            "https://u@fleet.example.com", "https://fleet.example.com?x",
            "https://fleet.example.com#x", "ftp://fleet.example.com"
        })
        {
            REQUIRE_MESSAGE(OAuthAddress::issuer(bad).empty(), bad);
        }

        REQUIRE(OAuthAddress::isResource("https://FLEET.example.com:8444/mcp", kIssuer));

        for (const char* bad :
        {
            "", "https://fleet.example.com/mcp", "https://fleet.example.com:8444",
            "https://fleet.example.com:8444/mcp/", "https://fleet.example.com:8444/mcp?x",
            "https://other.example:8444/mcp", "http://fleet.example.com:8444/mcp"
        })
        {
            REQUIRE_MESSAGE(!OAuthAddress::isResource(bad, kIssuer), bad);
        }
    }

    void whatLooksLikeAKey()
    {
        const std::string key = AccessKey::newSecret();

        REQUIRE(AccessKey::isSecret(key));

        for (const std::string& bad :
        {
            std::string(), key + "0", key.substr(1), key.substr(0, key.size() - 1) + "\"",
            key.substr(0, key.size() - 1) + "$"
        })
        {
            REQUIRE_MESSAGE(!AccessKey::isSecret(bad), bad);
        }
    }

    void whatAClientAsksFor()
    {
        const auto good = AuthorizeRequest::parse(query(), kIssuer);

        REQUIRE_MESSAGE((good.unusable.empty() && good.error.empty()), (good.unusable + good.why));
        REQUIRE((good.state == "s 1" && good.scopes == std::set{ KeyScope::Read, KeyScope::Private }));
        REQUIRE(AuthorizeRequest::parse(query({}, "scope"), kIssuer).scopes == std::set{ KeyScope::Read });
        REQUIRE(AuthorizeRequest::parse(query({ { "scope", "offline_access" } }), kIssuer).error.empty());

        // the program is told
        const std::vector<std::pair<std::map<std::string, std::string>, std::string>> told =
        {
            {
                { { "response_type", "token" } },
                "unsupported_response_type"
            },
            {
                { { "code_challenge", "" } },
                "invalid_request"
            },
            {
                { { "code_challenge", "short" } },
                "invalid_request"
            },
            {
                { { "code_challenge_method", "plain" } },
                "invalid_request"
            },
            {
                { { "code_challenge_method", "" } },
                "invalid_request"
            },
            {
                { { "resource", "" } },
                "invalid_target"
            },
            {
                { { "resource", "https://other.example/mcp" } },
                "invalid_target"
            },
            {
                { { "scope", "read run" } },
                "invalid_scope"
            },
            {
                { { "scope", "admin" } },
                "invalid_scope"
            }
        };

        for (const auto& [change, code] : told)
        {
            const auto request = AuthorizeRequest::parse(query(change), kIssuer);

            REQUIRE_MESSAGE((request.unusable.empty() && request.error == code),
                            (change.begin()->first + ": " + request.error + request.unusable));
            REQUIRE(!request.scopes.contains(KeyScope::Run));
        }

        // the person is told, and the browser goes nowhere
        const std::vector<std::map<std::string, std::string>> unknown =
        {
            {
                { "client_id", "" }
            },
            {
                { "client_id", "helper" }
            },
            {
                { "client_id", "http://client.example/c.json" }
            },
            {
                { "redirect_uri", "" }
            },
            {
                { "redirect_uri", "http://client.example/back" }
            },
            {
                { "redirect_uri", "javascript:alert(1)" }
            },
            {
                { "redirect_uri", "https://client.example/back#x" }
            },
            {
                { "redirect_uri", "app://back" }
            }
        };

        for (const auto& change : unknown)
        {
            REQUIRE_MESSAGE(!AuthorizeRequest::parse(query(change), kIssuer).unusable.empty(), change.begin()->second);
        }

        REQUIRE(!AuthorizeRequest::parse(query() + "&scope=read", kIssuer).unusable.empty()); // twice
        REQUIRE(!AuthorizeRequest::parse(std::string(9000, 'a'), kIssuer).unusable.empty());
    }

    void clientIds()
    {
        for (const char* good :
             { kClient, "https://claude.ai/oauth/claude-code-client-metadata", "https://client.example:8443/c" })
        {
            REQUIRE_MESSAGE(ClientMetadata::idProblem(good).empty(), good);
        }

        for (const char* bad :
             {
                 "https://client.example", "https://client.example/", "https://client.example/a?b",
                 "https://client.example/a#b", "https://u:p@client.example/a", "https://client.example/a/../b",
                 "https://client.example/%2e%2e/b", "https://127.0.0.1/a", "https://[::1]/a", "https://localhost/a",
                 "https://intranet/a", "https://2130706433/a", "https://10.1/a", "https://a.example./b"
             })
        {
            REQUIRE_MESSAGE(!ClientMetadata::idProblem(bad).empty(), bad);
        }
    }

    void whatAClientSaysAboutItself()
    {
        std::string why;
        const auto metadata = ClientMetadata::parse(document().dump(), kClient, &why);

        REQUIRE_MESSAGE(metadata, why);
        REQUIRE((metadata->name == "Helper" && metadata->host == "client.example" && metadata->refreshes &&
                 !metadata->onlyLocal()));

        for (const char* good :
        {
            "http://localhost:5000/callback", "http://127.0.0.1:61234/callback",
            "http://127.0.0.1/callback", "https://client.example/back?a=1"
        })
        {
            REQUIRE_MESSAGE(metadata->goesBackTo(good), good);
        }

        for (const char* bad :
             {
                 "http://127.0.0.1:5000/other", "http://127.0.0.1:5000/callback?x=1", "http://[::1]:5000/callback",
                 "https://127.0.0.1:5000/callback", "https://client.example/back", "https://client.example:444/back?a=1",
                 "https://client.example/back?a=2", "https://CLIENT.example/back?a=1",
                 "http://127.0.0.1.evil.example/callback", "http://u@127.0.0.1:5000/callback"
             })
        {
            REQUIRE_MESSAGE(!metadata->goesBackTo(bad), bad);
        }

        const std::vector<std::function<void(Json&)>> bends =
        {
            [](Json& j)
            {
                j.set("client_id", "https://other.example/c");
            },
            [](Json& j)
            {
                j.erase("client_id");
            },
            [](Json& j)
            {
                j.set("client_secret", "x");
            },
            [](Json& j)
            {
                j.set("token_endpoint_auth_method", "client_secret_post");
            },
            [](Json& j)
            {
                j.erase("client_name");
            },
            [](Json& j)
            {
                j.set("client_name", std::string(60, 'x'));
            },
            [](Json& j)
            {
                j.set("client_name", "Help\u202Eer");
            },
            [](Json& j)
            {
                j.erase("redirect_uris");
            },
            [](Json& j)
            {
                j.set("redirect_uris", "https://client.example/back");
            },
            [](Json& j)
            {
                Json array = Json::Array{};

                j.set("redirect_uris", array.push("app://back").push("http://client.example/back"));
            },
            [](Json& j)
            {
                Json array = Json::Array{};

                j.set("grant_types", array.push("client_credentials"));
            }
        };

        for (std::size_t i = 0; i < bends.size(); ++i)
        {
            Json json = document();

            bends[i](json);
            why.clear();
            REQUIRE_MESSAGE((!ClientMetadata::parse(json.dump(), kClient, &why) && !why.empty()), std::to_string(i));
        }

        for (const std::string& bad :
             { std::string("<html>"), std::string("[]"), std::string(), std::string(6000, ' ') + document().dump() })
        {
            REQUIRE(!ClientMetadata::parse(bad, kClient, &why));
        }
    }

    void publicAddresses()
    {
        const auto is = [](const std::string& text)
        {
            const auto p = text.find(':') == std::string::npos ? 4 : 16;
            unsigned char b[16] = {};

            if (p == 4)
            {
                unsigned v[4];

                REQUIRE(std::sscanf(text.c_str(), "%u.%u.%u.%u", v, v + 1, v + 2, v + 3) == 4);

                for (int i = 0; i < 4; ++i)
                {
                    b[i] = static_cast<unsigned char>(v[i]);
                }
            }
            else
            {
                // eight full groups
                unsigned v[8];

                REQUIRE(std::sscanf(text.c_str(), "%x:%x:%x:%x:%x:%x:%x:%x", v, v + 1, v + 2, v + 3, v + 4, v + 5,
                                    v + 6, v + 7) == 8);

                for (int i = 0; i < 8; ++i)
                {
                    b[2 * i] = static_cast<unsigned char>(v[i] >> 8);
                    b[2 * i + 1] = static_cast<unsigned char>(v[i]);
                }
            }

            return io::PublicAddress::is({ b, std::size_t(p) });
        };

        for (const char* yes :
        {
            "8.8.8.8", "172.32.0.1", "172.15.0.1", "100.128.0.1", "192.169.0.1", "2606:4700:0:0:0:0:0:1",
            "0:0:0:0:0:ffff:808:808", "64:ff9b:0:0:0:0:808:808"
        })
        {
            REQUIRE_MESSAGE(is(yes), yes);
        }

        for (const char* no :
        {
            "0.0.0.0", "10.1.2.3", "100.64.0.1", "127.0.0.1", "127.9.9.9", "169.254.169.254", "172.16.0.1",
            "172.31.255.255", "192.0.0.1", "192.168.1.1", "198.18.0.1", "198.19.0.1", "224.0.0.1", "255.255.255.255",
            "0:0:0:0:0:0:0:0", "0:0:0:0:0:0:0:1", "0:0:0:0:0:ffff:7f00:1", "0:0:0:0:0:ffff:a9fe:a9fe",
            "64:ff9b:0:0:0:0:a00:1", "64:ff9b:1:0:0:0:0:1", "fe80:0:0:0:0:0:0:1", "fc00:0:0:0:0:0:0:1",
            "fd12:0:0:0:0:0:0:1", "ff02:0:0:0:0:0:0:1", "2001:0:0:0:0:0:0:1", "2001:db8:0:0:0:0:0:1",
            "2002:7f00:1:0:0:0:0:1"
        })
        {
            REQUIRE_MESSAGE(!is(no), no);
        }

        REQUIRE((!io::PublicAddress::is(std::span<const unsigned char>{})));
    }

    // The real way out, at a listener of this computer: with the option nothing arrives, not even a connection's first
    // request.
    void nothingIsFetchedFromThisComputer()
    {
        std::atomic<int> asked{ 0 };

        const auto answerSecret = [&](const http::ResponderPtr& s, const http::Request&)
        {
            ++asked;
            s->send(200, "secret");
        };

        http::HttpServer inside({}, answerSecret);
        std::string why;

        REQUIRE_MESSAGE(inside.start(&why), why);

        const auto fetch = [&](const std::string& url, bool open)
        {
            io::HttpRequest request;
            request.url = url;
            request.publicOnly = open;

            return BoundedFetch::run(std::move(request), { std::chrono::milliseconds(3000), 5120 });
        };

        const std::string port = std::to_string(inside.port());

        UPDRAFT_COMPARE(fetch("http://127.0.0.1:" + port + "/", false).body, std::string("secret")); // it is there
        UPDRAFT_COMPARE(asked.load(), 1);

        for (const std::string& url :
             {
                 "http://127.0.0.1:" + port + "/", "https://127.0.0.1:" + port + "/", "https://localhost:" + port + "/",
                 "https://[::1]:" + port + "/", std::string("file:///etc/hosts")
             })
        {
            const auto result = fetch(url, true);

            REQUIRE_MESSAGE((result.status == 0 && result.body.empty() && !result.error.empty()), url);
        }

        UPDRAFT_COMPARE(asked.load(), 1);
    }

    void waitingIsBounded()
    {
        struct One
        {
            std::string network;
            std::string site;
            std::int64_t until;
        };

        Waiting<One> waiting(
        {
            .perNetwork = 2,
            .perSite = 3,
            .most = 4
        });

        REQUIRE(waiting.keep("a", { "n1", "s1", 10 }, 1).empty());
        REQUIRE(waiting.keep("b", { "n1", "s1", 10 }, 1).empty());
        REQUIRE((waiting.keep("c", { "n1", "s1", 10 }, 1).size() == 1 && !waiting.find("a", 1) &&
                 waiting.find("b", 1))); // its own oldest
        REQUIRE(waiting.keep("d", { "n2", "s1", 10 }, 1).empty());
        REQUIRE((waiting.keep("e", { "n3", "s1", 10 }, 1).size() == 1 && !waiting.find("b", 1))); // the site's
        REQUIRE(waiting.keep("f", { "n4", "s2", 20 }, 1).empty());
        REQUIRE((waiting.keep("g", { "n5", "s3", 20 }, 1).size() == 1 && !waiting.find("c", 1) &&
                 waiting.size() == 4)); // of whoever holds the most
        REQUIRE(!waiting.find("d", 10));
        REQUIRE((waiting.dropOver(10).size() == 2 && waiting.size() == 2));
    }

    static void grantsOn(db::Database& database)
    {
        AccountStore accounts(database);
        std::string why;
        std::string id;

        REQUIRE_MESSAGE(accounts.createTables(&why), why);

        AccountAdmin admin(accounts, {});

        const AccountAdmin::By me
        {
            "tests",
            ""
        };

        REQUIRE(admin.create({ "pat", "", "hash", Role::Admin, false }, me, &id).empty());
        REQUIRE(admin.create({ "sam", "", "hash", Role::Admin, false }, me).empty());

        const ClientGrantStore store(database);

        ClientGrant grant
        {
            .account = id,
            .client = kClient,
            .name = "Helper (client.example)",
            .backTo = "127.0.0.1",
            .method = "password",
            .scopes = { KeyScope::Read, KeyScope::Sign },
            .created = 100,
            .lastUsed = 100,
            .expires = 5'000'000'000
        };

        ClientGrant wide = grant;

        wide.scopes.insert(KeyScope::Run);
        REQUIRE(store.add(wide).empty()); // never
        wide.scopes = { KeyScope::Sign };
        REQUIRE(store.add(wide).empty());
        grant.id = store.add(grant);
        REQUIRE(!grant.id.empty());

        const std::string access = ClientGrantStore::newAccess();
        const std::string refresh = ClientGrantStore::newFamily();

        REQUIRE(store.issue(grant, access, 1000, refresh));
        REQUIRE((store.byAccess(access, 999) && store.byAccess(access, 999)->scopes == grant.scopes &&
                 !store.byAccess(access, 1000)));

        const auto first = store.byRefresh(refresh);

        REQUIRE((first && first->current && first->grant.id == grant.id && first->grant.client == kClient));

        // stored as hashes
        for (const char* table : { "auth_grants", "auth_grant_tokens" })
        {
            if (const auto rows = database.query(std::string("SELECT * FROM ") + table))
            {
                holdNoToken(*rows, access, refresh);
            }
        }

        // one use: the next has the same family, and the one before is known as used
        const std::string next = ClientGrantStore::nextTurn(refresh);
        const std::string second = ClientGrantStore::newAccess();

        REQUIRE((next != refresh && next.size() == refresh.size()));
        REQUIRE(store.issue(grant, second, 1000, next));
        REQUIRE((store.byRefresh(next)->current && store.byRefresh(refresh) && !store.byRefresh(refresh)->current));
        REQUIRE((store.byAccess(access, 500) && store.byAccess(second, 500))); // what is on its way still arrives

        for (const std::string& bad :
        {
            std::string(), std::string("updraft_refresh_"), refresh + "0", access,
            "updraft_refresh_" + std::string(128, '0')
        })
        {
            REQUIRE(!store.byRefresh(bad));
        }

        REQUIRE((!store.byAccess(refresh, 500) && ClientGrantStore::nextTurn(access).empty()));

        // a row that says more than it can opens nothing
        REQUIRE(database.execute("UPDATE auth_grants SET scopes = 'read run' WHERE id = ?", { grant.id }));
        REQUIRE(store.byAccess(access, 500)->scopes.empty());
        REQUIRE(database.execute("UPDATE auth_grants SET scopes = 'read' WHERE id = ?", { grant.id }));
        UPDRAFT_COMPARE(store.of("").size(), std::size_t(1));
        REQUIRE(store.of("nobody").empty());

        // unused for long, it is over
        REQUIRE(!store.byAccess(ClientGrantStore::newAccess(), 500));
        REQUIRE(ClientGrant(*store.byId(grant.id)).over(100 + ClientGrant::kIdle));

        // whatever ends the sessions ends it
        REQUIRE(admin.setRole(id, Role::Viewer, me).empty());
        REQUIRE((!store.byId(grant.id) && !store.byAccess(second, 500) && !store.byRefresh(next)));
        REQUIRE(!store.issue(grant, ClientGrantStore::newAccess(), 1000,
                             ClientGrantStore::nextTurn(next))); // not even for somebody at it already
        REQUIRE(database.query("SELECT * FROM auth_grant_tokens")->empty());
        grant.id = store.add(grant);
        REQUIRE(store.issue(grant, access, 1000, refresh));
        store.dropOver(101 + ClientGrant::kIdle);
        REQUIRE((store.of("").empty() && database.query("SELECT * FROM auth_grant_tokens")->empty()));
        grant.id = store.add(grant);
        REQUIRE((store.issue(grant, access, 1000, refresh) && store.remove(grant.id) && !store.byAccess(access, 500)));
    }

    void grants()
    {
        std::string err;
        const auto database = db::Database::open("sqlite::memory:", &err);

        REQUIRE(database);
        grantsOn(*database);
    }

    void grantsOnPostgres()
    {
#ifndef UPDRAFT_HAVE_POSTGRES
        UPDRAFT_SKIP("built without PostgreSQL support");
#else
        const char* url = std::getenv("UPDRAFT_TEST_PG_URL");

        if (!url)
        {
            UPDRAFT_SKIP("set UPDRAFT_TEST_PG_URL to run against PostgreSQL");
        }

        db::PostgresDriver::install();

        std::string err;
        const auto database = db::Database::open(url, &err);

        REQUIRE_MESSAGE(database, err.c_str());

        for (const char* t :
        {
            "auth_settings", "auth_accounts", "auth_sessions", "auth_recovery_codes", "auth_devices",
            "auth_access_keys", "auth_grants", "auth_grant_tokens"
        })
        {
            database->execute(std::string("DROP TABLE IF EXISTS ") + t);
        }

        grantsOn(*database);
#endif
    }
};

UPDRAFT_CASE(TstOauthParts, formsAreReadStrictly)
UPDRAFT_CASE(TstOauthParts, addressesOfThisServer)
UPDRAFT_CASE(TstOauthParts, whatLooksLikeAKey)
UPDRAFT_CASE(TstOauthParts, whatAClientAsksFor)
UPDRAFT_CASE(TstOauthParts, clientIds)
UPDRAFT_CASE(TstOauthParts, whatAClientSaysAboutItself)
UPDRAFT_CASE(TstOauthParts, publicAddresses)
UPDRAFT_CASE(TstOauthParts, nothingIsFetchedFromThisComputer)
UPDRAFT_CASE(TstOauthParts, waitingIsBounded)
UPDRAFT_CASE(TstOauthParts, grants)
UPDRAFT_CASE(TstOauthParts, grantsOnPostgres)
