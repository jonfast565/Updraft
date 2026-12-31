// Company sign-in (OpenID Connect) against a stand-in provider on loopback: the whole flow, then every way it must be
// refused, one at a time. No browser is opened and no real provider is contacted.
#include "../../libs/fleet_server/src/ServerConfig.h"
#include "AccountsServer.h"
#include "ApprovalKey.h"
#include "FakeProvider.h"
#include "support/TempDir.h"
#include "updraft/accounts/BoundedFetch.h"
#include "updraft/accounts/KeySet.h"
#include "updraft/accounts/OidcDiscovery.h"
#include "updraft/accounts/OidcProvider.h"
#include "updraft/accounts/SsoConfig.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <sodium.h>

using namespace updraft;
using accounts::Role;
using accounts::SsoConfig;
using base::Json;
using test::AccountsServer;
using test::FakeProvider;
using test::ApprovalKey;

class TstSso
{
    // A server with the stand-in as its provider.
    struct Company
    {
        AccountsServer s;
        FakeProvider idp
        {
            [this]
            {
                return s.clock.load();
            }
        };

        explicit Company(const std::function<void(SsoConfig&)>& bend = {}, const std::string& file = {})
            : s(file)
        {
            SsoConfig config;
            config.name = "Example Corp";
            config.issuer = idp.issuer();
            config.clientId = "updraft";
            config.allowLoopbackHttp = true;

            config.groupRoles =
            {
                {
                    "staff",
                    Role::Viewer
                },
                {
                    "it",
                    Role::Operator
                },
                {
                    "it-admins",
                    Role::Admin
                }
            };

            if (bend)
            {
                bend(config);
            }

            s.options().accounts.sso = config;
            s.start();
        }

        struct Try
        {
            std::string verifier;
            std::string state;
            std::string url;
            std::string code;
        };

        Try begin(int port = 45678)
        {
            Try t;
            t.verifier = s.verifier();
            const auto answer = s.call("POST", "/admin/session/sso/start", "",
                                       Json()
                                           .set("challenge", base::Base64Url::encode(base::Crypto::sha256(t.verifier)))
                                           .set("redirect_uri", s.redirect(port)));

            REQUIRE_MESSAGE(answer.status == 200, answer.text.c_str());
            t.state = answer.body["state"].asString();
            t.url = answer.body["url"].asString();
            return t;
        }

        // What the browser would do: open the page, and be sent back with a code.
        static void browse(Try& t)
        {
            std::string location;
            io::EventLoop loop;
            io::CurlHttpClient http(loop);
            io::HttpClient::Handlers handlers;

            handlers.onResponse = [&](const io::HttpResponse& r)
            {
                location = r.header("Location");
                return true;
            };

            handlers.onDone = [&](const base::Error*)
            {
                loop.stop();
            };

            io::HttpRequest request;
            request.url = t.url;
            const auto call = http.send(request, std::move(handlers));

            loop.run();

            const auto query = http::Query::parse(location.substr(location.find('?') + 1));

            t.code = query.value("code");
            UPDRAFT_COMPARE(query.value("state"), t.state);
        }

        AccountsServer::Answer finish(const Try& t)
        {
            return s.call(
                "POST", "/admin/session/sso/finish", "",
                Json().set("state", t.state).set("code", t.code).set("verifier", t.verifier).set("client", "tests"));
        }

        AccountsServer::Answer signIn()
        {
            Try first = begin();

            browse(first);
            return finish(first);
        }

        void refusedFor(const std::string& detail) // a sign-in that must fail, for this reason
        {
            const auto answer = signIn();

            REQUIRE_MESSAGE(answer.status == 401, (detail + ": " + answer.text).c_str());
            REQUIRE_MESSAGE(answer.text.find("token\"") == std::string::npos, answer.text.c_str());
            REQUIRE_MESSAGE(s.happened("sign-in-failed", detail), (detail + ": " + s.events().back().detail).c_str());

            bool none = true;

            const auto lookForAccounts = [&]
            {
                none = s.server().accounts().store().all().empty();
            };

            s.server().exclusively(lookForAccounts);
            REQUIRE(none);
        }

        std::size_t accountCount()
        {
            std::size_t count = 0;

            const auto countAccounts = [&]
            {
                count = s.server().accounts().store().all().size();
            };

            s.server().exclusively(countAccounts);
            return count;
        }
    };

public:
    // An admin who came through the company may have the server sign when the provider says that it asked for a second
    // factor.
    void anAdminOfTheCompanyMayApprove()
    {
        const auto bend = [](SsoConfig& s)
        {
            s.groupRoles =
            {
                {
                    "staff",
                    Role::Admin
                }
            };
        };

        Company company(bend);

        UPDRAFT_COMPARE(company.s.call("POST", "/admin/policy", company.signIn().body["token"].asString()).status,
                        409); // it may ask; this server has no signer

        company.idp.bendClaims = [](Json& j)
        {
            j.set("amr", *Json::parse(R"(["pwd"])"));
        };

        const auto answer = company.s.call("POST", "/admin/policy", company.signIn().body["token"].asString());

        // nor does a sign-in that said so go on when the provider takes it back
        company.idp.bendClaims = {};

        const std::string was = company.signIn().body["token"].asString();

        company.idp.bendClaims = [](Json& j)
        {
            j.set("amr", *Json::parse(R"(["pwd"])"));
        };

        UPDRAFT_COMPARE(company.s.call("POST", "/admin/policy", was).status, 409);
        company.s.clock += 15 * 60;
        UPDRAFT_COMPARE(company.s.call("POST", "/admin/session/renew", was).status, 200);
        UPDRAFT_COMPARE(company.s.call("POST", "/admin/policy", was).status, 403);
        REQUIRE_MESSAGE(
            (answer.status == 403 && answer.text.find("did not confirm a second factor") != std::string::npos),
            answer.text);
    }

    void signsSomeoneInByIssuerAndSubject()
    {
        Company company;
        const auto in = company.signIn();

        REQUIRE_MESSAGE(in.status == 200, in.text.c_str());
        UPDRAFT_COMPARE(in.body["user"].asString(), std::string("pat@example.com"));
        UPDRAFT_COMPARE(in.body["display_name"].asString(), std::string("Pat Person"));
        UPDRAFT_COMPARE(in.body["role"].asString(), std::string("viewer"));
        UPDRAFT_COMPARE(in.body["method"].asString(), std::string("sso"));
        UPDRAFT_COMPARE(in.body["amr"].asString(), std::string("pwd mfa"));
        UPDRAFT_COMPARE(in.body["renew_in"].asInt(), std::int64_t(900));

        const std::string token = in.body["token"].asString();

        UPDRAFT_COMPARE(company.s.call("GET", "/admin/machines", token).status, 200);
        UPDRAFT_COMPARE(company.s.call("POST", "/admin/commands", token).status, 403);
        UPDRAFT_COMPARE(company.idp.lastAuthorize["method"].asString(), std::string("S256"));
        UPDRAFT_COMPARE(company.idp.lastAuthorize["scope"].asString(),
                        std::string("openid profile email offline_access"));

        // another address, the same person; and someone else who was given the old address
        {
            std::lock_guard guard(company.idp.lock);

            company.idp.person.set("email", "pat.new@example.com");
        }

        UPDRAFT_COMPARE(company.signIn().body["user"].asString(), std::string("pat@example.com"));

        {
            std::lock_guard guard(company.idp.lock);

            company.idp.person.set("sub", "person-2").set("email", "pat@example.com");
        }

        const std::string second = company.signIn().body["user"].asString();

        REQUIRE(second != "pat@example.com");
        REQUIRE(second.starts_with("pat@example.com-"));
        UPDRAFT_COMPARE(company.accountCount(), std::size_t(2));

        const auto options = company.s.call("GET", "/admin/sign-in", "").body;

        UPDRAFT_COMPARE(options["sso"]["name"].asString(), std::string("Example Corp"));
    }

    void anEcKeyWorksToo()
    {
        Company company;
        company.idp.key = company.idp.published = std::make_shared<ApprovalKey>(ApprovalKey::Kind::Ec, "e1");
        const auto in = company.signIn();

        REQUIRE_MESSAGE(in.status == 200, in.text.c_str());
    }

    void aClientSecretGoesToTheProviderOnly()
    {
        const auto bend = [](SsoConfig& x)
        {
            x.clientSecret = "made-up-secret";
        };

        Company company(bend);
        company.idp.clientSecret = "made-up-secret";
        auto first = company.begin();

        REQUIRE(first.url.find("made-up-secret") == std::string::npos);
        Company::browse(first);

        const auto in = company.finish(first);

        REQUIRE_MESSAGE(in.status == 200, in.text.c_str());
        REQUIRE(company.s.call("GET", "/admin/sign-in", "").text.find("made-up-secret") == std::string::npos);
        company.idp.clientSecret = "changed";
        UPDRAFT_COMPARE(company.signIn().status, 503); // our set-up is wrong; that says nothing about the person
    }

    void badTokensAreRefusedOneByOne()
    {
        struct Case
        {
            const char* detail;
            std::function<void(Json&)> bend;
        };

        const std::vector<Case> claims =
        {
            {
                "another issuer",
                [](Json& j)
                {
                    j.set("iss", "https://evil.example");
                }
            },
            {
                "another issuer",
                [](Json& j)
                {
                    j.set("iss", j["iss"].asString() + "/");
                }
            },
            {
                "another issuer",
                [](Json& j)
                {
                    j.erase("iss");
                }
            },
            {
                "meant for another client",
                [](Json& j)
                {
                    j.set("aud", "someone-else");
                }
            },
            {
                "meant for another client",
                [](Json& j)
                {
                    Json array = Json::Array{};

                    array.push("updraft").push("someone-else");
                    j.set("aud", array).set("azp", "updraft");
                }
            },
            {
                "meant for another client",
                [](Json& j)
                {
                    j.erase("aud");
                }
            },
            {
                "issued to another client",
                [](Json& j)
                {
                    j.set("azp", "someone-else");
                }
            },
            {
                "not from this sign-in",
                [](Json& j)
                {
                    j.set("nonce", "another");
                }
            },
            {
                "not from this sign-in",
                [](Json& j)
                {
                    j.erase("nonce");
                }
            },
            {
                "has expired",
                [](Json& j)
                {
                    j.set("exp", j["iat"].asInt() - 61);
                }
            },
            {
                "has no times",
                [](Json& j)
                {
                    j.erase("exp");
                }
            },
            {
                "has no times",
                [](Json& j)
                {
                    j.set("exp", "soon");
                }
            },
            {
                "a future date",
                [](Json& j)
                {
                    j.set("iat", j["iat"].asInt() + 600).set("exp", j["iat"].asInt() + 6000);
                }
            },
            {
                "not valid yet",
                [](Json& j)
                {
                    j.set("nbf", j["iat"].asInt() + 600);
                }
            },
            {
                "does not say who",
                [](Json& j)
                {
                    j.erase("sub");
                }
            },
            {
                "does not say who",
                [](Json& j)
                {
                    j.set("sub", std::string(256, 'x'));
                }
            },
            {
                "in no allowed group",
                [](Json& j)
                {
                    j.erase("groups");
                }
            },
            {
                "in no allowed group",
                [](Json& j)
                {
                    Json array = Json::Array{};

                    array.push("guests");
                    j.set("groups", array);
                }
            },
            {
                "in too many groups",
                [](Json& j)
                {
                    j.erase("groups");
                    j.set("_claim_names", Json().set("groups", "src1"));
                }
            },
        };

        for (const Case& k : claims)
        {
            Company company;
            company.idp.bendClaims = k.bend;

            company.refusedFor(k.detail);
        }

        // a little clock drift is fine
        Company company;

        company.idp.bendClaims = [](Json& j)
        {
            j.set("exp", j["iat"].asInt() - 30).set("nbf", j["iat"].asInt() + 30);
        };

        UPDRAFT_COMPARE(company.signIn().status, 200);
    }

    void badSignaturesAreRefusedOneByOne()
    {
        struct Case
        {
            const char* detail;
            std::function<std::string(FakeProvider&, const Json&)> mint;
        };

        const auto stranger = std::make_shared<ApprovalKey>(ApprovalKey::Kind::Rsa, "k1");
        const auto ec = std::make_shared<ApprovalKey>(ApprovalKey::Kind::Ec, "k1");

        const auto header = [](const char* alg)
        {
            return Json().set("alg", alg).set("kid", "k1");
        };

        const std::vector<Case> cases =
        {
            {
                "signature is wrong",
                [&](FakeProvider&, const Json& j)
                {
                    return FakeProvider::token(j, *stranger, header("RS256"));
                }
            },
            {
                "algorithm is not allowed",
                [&](FakeProvider& p, const Json& j)
                {
                    return FakeProvider::token(j, *p.key, header("none"));
                }
            },
            {
                "algorithm is not allowed",
                [&](FakeProvider& p, const Json& j)
                {
                    return FakeProvider::token(j, *p.key, header("RS512"));
                }
            },
            {
                "algorithm is not allowed",
                [&](FakeProvider& p, const Json& j)
                {
                    return FakeProvider::token(j, *p.key, header("PS256"));
                }
            },
            // key confusion: an HMAC with the public key, which everyone has, as its secret
            {
                "algorithm is not allowed",
                [&](FakeProvider& p, const Json& j)
                {
                    return FakeProvider::hmacToken(j, p.key->modulus(), header("HS256"));
                }
            },
            {
                "signature is wrong",
                [&](FakeProvider& p, const Json& j)
                {
                    return FakeProvider::hmacToken(j, p.key->modulus(), header("RS256"));
                }
            },
            {
                "algorithm is not its key's",
                [&](FakeProvider&, const Json& j)
                {
                    return FakeProvider::token(j, *ec, header("ES256"));
                }
            },
            {
                "unknown key",
                [&](FakeProvider& p, const Json& j)
                {
                    return FakeProvider::token(j, *p.key, Json().set("alg", "RS256").set("kid", "k9"));
                }
            },
            {
                "an extension",
                [&](FakeProvider& p, const Json& j)
                {
                    return FakeProvider::token(j, *p.key, header("RS256").set("crit", Json::Array{}));
                }
            },
            {
                "signature is wrong",
                [&](FakeProvider& p, const Json& j)
                {
                    // claims changed after signing
                    const std::string token = p.token(j);
                    Json json = j;

                    json.set("groups", *Json::parse(R"(["it-admins"])"));
                    return token.substr(0, token.find('.') + 1) + base::Base64Url::encode(json.dump()) +
                           token.substr(token.rfind('.'));
                }
            },
            {
                "not a signed ID token",
                [](FakeProvider& p, const Json& j)
                {
                    const std::string token = p.token(j);

                    return token.substr(0, token.rfind('.') + 1);
                }
            },
            {
                "not a signed ID token",
                [](FakeProvider& p, const Json& j)
                {
                    const std::string token = p.token(j);

                    return token.substr(0, token.rfind('.'));
                }
            },
            {
                "not a signed ID token",
                [](FakeProvider& p, const Json& j)
                {
                    return p.token(j) + "=";
                }
            },
            {
                "not a signed ID token",
                [](FakeProvider& p, const Json& j)
                {
                    return p.token(j) + ".x";
                }
            },
            {
                "too long",
                [](FakeProvider& p, const Json& j)
                {
                    return p.token(Json(j).set("pad", std::string(70000, 'x')));
                }
            },
            {
                "no ID token",
                [](FakeProvider&, const Json&)
                {
                    return std::string();
                }
            },
        };

        for (const Case& k : cases)
        {
            Company company;

            company.idp.mint = [&](const Json& j)
            {
                return k.mint(company.idp, j);
            };

            company.refusedFor(k.detail);
        }
    }

    void theProvidersKeysMayChange()
    {
        Company company;

        UPDRAFT_COMPARE(company.signIn().status, 200);
        company.idp.key = company.idp.published = std::make_shared<ApprovalKey>(ApprovalKey::Kind::Rsa, "k2");
        company.idp.keepRefresh = true;

        const auto in = company.signIn(); // at that very moment

        UPDRAFT_COMPARE(in.status, 200);

        const int fetched = company.idp.keyFetches;

        company.idp.key = std::make_shared<ApprovalKey>(ApprovalKey::Kind::Rsa, "k3"); // never published

        for (int i = 0; i < 4; ++i)
        {
            UPDRAFT_COMPARE(company.signIn().status, 503);
        }

        UPDRAFT_COMPARE(int(company.idp.keyFetches),
                        fetched); // unknown keys do not make the server hammer the provider
        company.s.clock += 61;
        UPDRAFT_COMPARE(company.signIn().status, 401);
        UPDRAFT_COMPARE(int(company.idp.keyFetches), fetched + 1);

        // Two changes one after the other: whoever is signed in waits a minute and stays.
        company.s.clock += 14 * 60;

        const std::string token = in.body["token"].asString();

        company.idp.key = company.idp.published = std::make_shared<ApprovalKey>(ApprovalKey::Kind::Rsa, "k4");
        UPDRAFT_COMPARE(company.signIn().status, 200);
        company.idp.key = company.idp.published = std::make_shared<ApprovalKey>(ApprovalKey::Kind::Rsa, "k5");
        UPDRAFT_COMPARE(company.s.call("POST", "/admin/session/renew", token).status, 503);
        company.s.clock += 61;
        UPDRAFT_COMPARE(company.s.call("POST", "/admin/session/renew", token).status, 200);
    }

    void whoGetsInIsDecidedByVerifiedClaims()
    {
        const auto domains = [](SsoConfig& x)
        {
            x.groupRoles.clear();
            x.emailDomains = { "example.com" };
            x.defaultRole = Role::Viewer;
        };

        const auto setUnverified = [](Json& j)
        {
            j.set("email_verified", false);
        };

        const auto dropVerified = [](Json& j)
        {
            j.erase("email_verified");
        };

        const auto setForeignMail = [](Json& j)
        {
            j.set("email", "pat@evil.example");
        };

        const auto setDoubleMail = [](Json& j)
        {
            j.set("email", "pat@example.com@evil.example");
        };

        const auto setSimilarMail = [](Json& j)
        {
            j.set("email", "pat@notexample.com");
        };

        const auto dropMail = [](Json& j)
        {
            j.erase("email");
        };

        for (const auto& [detail, bend] : std::vector<std::pair<std::string, std::function<void(Json&)>>>
        {
            { "is not verified", setUnverified },
            { "is not verified", dropVerified },
            { "not in an allowed domain", setForeignMail },
            { "not in an allowed domain", setDoubleMail },
            { "not in an allowed domain", setSimilarMail },
            { "not in an allowed domain", dropMail }
        })
        {
            Company company(domains);
            company.idp.bendClaims = bend;

            company.refusedFor(detail);
        }

        Company ok(domains);

        UPDRAFT_COMPARE(ok.signIn().body["role"].asString(), std::string("viewer"));

        const auto setHostedDomain = [&](SsoConfig& x)
        {
            domains(x);
            x.hostedDomains = { "example.com" };
        };

        Company hosted(setHostedDomain);

        hosted.refusedFor("not in an allowed organisation"); // a private Google account with such an address has no hd

        hosted.idp.bendClaims = [](Json& j)
        {
            j.set("hd", "example.com");
        };

        UPDRAFT_COMPARE(hosted.signIn().status, 200);

        Company best;

        best.idp.bendClaims = [](Json& j)
        {
            j.set("groups", *Json::parse(R"(["staff","it-admins","it"])"));
        };

        UPDRAFT_COMPARE(best.signIn().body["role"].asString(), std::string("admin"));

        // the provider's word on the second factor
        const auto needSecondFactor = [](SsoConfig& x)
        {
            x.requireSecondFactor = true;
        };

        Company strict(needSecondFactor);

        strict.idp.bendClaims = [](Json& j)
        {
            j.erase("amr");
        };

        strict.refusedFor("no second factor");

        strict.idp.bendClaims = [](Json& j)
        {
            j.set("amr", *Json::parse(R"(["pwd"])"));
        };

        strict.refusedFor("no second factor");
        strict.idp.bendClaims = {};
        UPDRAFT_COMPARE(strict.signIn().status, 200);
    }

    void theStartMustAskForARedirectToThisMachine()
    {
        const auto bend = [](SsoConfig& x)
        {
            x.redirectPorts = { 45678, 45679 };
        };

        Company company(bend);
        const std::string good = base::Base64Url::encode(base::Crypto::sha256("x"));

        const auto start = [&](const std::string& challenge, const std::string& redirect)
        {
            return company.s
                .call("POST", "/admin/session/sso/start", "",
                      Json().set("challenge", challenge).set("redirect_uri", redirect))
                .status;
        };

        UPDRAFT_COMPARE(start(good, company.s.redirect(45679)), 200);
        UPDRAFT_COMPARE(start(good, company.s.redirect(50000)), 400);
        UPDRAFT_COMPARE(start(good, "http://127.0.0.1:45678/callback/" + base::Origin::tag("https://other.example")),
                        400);

        for (const std::string& bad : std::vector<std::string>
        {
            "http://127.0.0.1:45678/callback", company.s.redirect() + "?x=1", company.s.redirect() + "/",
            company.s.redirect() + "#x", "https://evil.example/callback",
            "http://127.0.0.1.evil.example:45678/callback", "http://127.0.0.1:45678/callback?x=1",
            "http://x@127.0.0.1:45678/callback", "http://127.0.0.1:45678/other", "http://localhost:45678/callback",
            "http://127.0.0.1/callback", ""
        })
        {
            REQUIRE_MESSAGE(start(good, bad) == 400, bad.c_str());
        }

        for (const char* bad : { "", "plain", "dG9vIHNob3J0" })
        {
            UPDRAFT_COMPARE(start(bad, company.s.redirect()), 400);
        }
    }

    // The code is worth nothing without the verifier, which never leaves the program that started the sign-in.
    void aStolenCodeIsWorthNothing()
    {
        Company company;
        auto first = company.begin();

        Company::browse(first);

        auto thief = first;
        thief.verifier = company.s.verifier();

        UPDRAFT_COMPARE(company.finish(thief).status, 401);
        thief.verifier = "";
        UPDRAFT_COMPARE(company.finish(thief).status, 401);
        UPDRAFT_COMPARE(company.idp.tokenCalls.load(), 0); // it did not even reach the provider

        auto mine = company.begin(); // the thief's own sign-in, with the stolen code
        mine.code = first.code;

        UPDRAFT_COMPARE(company.finish(mine).status, 401); // the provider ties the code to the first challenge
        REQUIRE(company.s.happened("sign-in-failed", "wrong PKCE verifier"));

        auto again = company.begin();

        Company::browse(again);

        auto wrongState = again;
        wrongState.state = base::Base64Url::encode(base::Crypto::randomBytes(32));

        UPDRAFT_COMPARE(company.finish(wrongState).status, 401);
        UPDRAFT_COMPARE(company.finish(again).status, 200);
        UPDRAFT_COMPARE(company.finish(again).status, 401); // once

        auto slow = company.begin();

        Company::browse(slow);
        company.s.clock += 601;
        UPDRAFT_COMPARE(company.finish(slow).status, 401);
        REQUIRE(company.s.happened("sign-in-failed", "unknown or expired state"));
    }

    void twoSignInsAtOnceStayApart()
    {
        Company company;
        auto first = company.begin(45678);
        auto otherFirst = company.begin(45679);

        Company::browse(first);

        {
            std::lock_guard guard(company.idp.lock);

            company.idp.person.set("sub", "person-2").set("email", "sam@example.com");
        }

        Company::browse(otherFirst);
        UPDRAFT_COMPARE(company.finish(otherFirst).body["user"].asString(), std::string("sam@example.com"));
        UPDRAFT_COMPARE(company.finish(first).body["user"].asString(), std::string("pat@example.com"));

        auto one = company.begin(45678);
        auto two = company.begin(45679);

        Company::browse(one);
        Company::browse(two);
        one.code = two.code;
        UPDRAFT_COMPARE(company.finish(one).status, 401); // one's state with two's code

        // the server keeps only so many open for one address
        std::vector<Company::Try> many;

        for (int i = 0; i < 7; ++i)
        {
            many.push_back(company.begin());
        }

        Company::browse(many.front());
        Company::browse(many.back());
        UPDRAFT_COMPARE(company.finish(many.front()).status, 401);
        UPDRAFT_COMPARE(company.finish(many.back()).status, 200);
    }

    void aProviderThatIsDownSlowOrTalksNonsense()
    {
        for (const auto& [path, body] :
             std::vector<std::pair<std::string, std::string>>
             {
                 { "/token", "<html>" },
                 { "/token", "[]" },
                 { "/token", std::string(600 * 1024, ' ') },
                 { "/keys", "{\"keys\":[]}" },
                 { "/keys", "nope" },
                 { "/keys", std::string(600 * 1024, ' ') }
             })
        {
            Company company;
            auto first = company.begin();

            Company::browse(first);
            company.idp.raw[path] = body;

            const auto result = company.finish(first);

            REQUIRE_MESSAGE(result.status == 503, (path + ": " + result.text).c_str());
        }

        const auto startFails = [](Company& c)
        {
            const auto answer = c.s.call("POST", "/admin/session/sso/start", "",
                                         Json()
                                             .set("challenge", base::Base64Url::encode(base::Crypto::sha256("x")))
                                             .set("redirect_uri", c.s.redirect()));

            REQUIRE_MESSAGE(answer.status == 503, answer.text.c_str());
        };

        const auto setForeignIssuer = [](Json& j)
        {
            j.set("issuer", "https://evil.example");
        };

        const auto setPlainEndpoint = [](Json& j)
        {
            j.set("token_endpoint", "http://192.0.2.1/token");
        };

        const auto setKeysWithPassword = [](Json& j)
        {
            j.set("jwks_uri", "https://u:p@127.0.0.1/keys");
        };

        const auto dropAuthorization = [](Json& j)
        {
            j.erase("authorization_endpoint");
        };

        const auto setPlainChallenge = [](Json& j)
        {
            j.set("code_challenge_methods_supported", *Json::parse(R"(["plain"])"));
        };

        const auto setTokenResponse = [](Json& j)
        {
            j.set("response_types_supported", *Json::parse(R"(["id_token"])"));
        };

        for (const std::function<void(Json&)>& bend :
             std::vector<std::function<void(Json&)>>
             {
                 setForeignIssuer, setPlainEndpoint, setKeysWithPassword, dropAuthorization, setPlainChallenge,
                 setTokenResponse
             })
        {
            Company company;
            company.idp.bendDiscovery = bend;

            startFails(company);
        }

        const auto setClosedPort = [](SsoConfig& x)
        {
            x.issuer = "http://127.0.0.1:1";
        };

        Company down(setClosedPort);

        startFails(down);

        // slow: the sign-in fails in time, and a password still works meanwhile
        AccountsServer server;

        const auto now = [&]
        {
            return server.clock.load();
        };

        FakeProvider slow(now);
        slow.delayMs = 1500;
        SsoConfig config;
        config.name = "Slow Corp";
        config.issuer = slow.issuer();
        config.clientId = "updraft";
        config.allowLoopbackHttp = true;

        config.groupRoles =
        {
            {
                "staff",
                Role::Viewer
            }
        };

        server.options().accounts.sso = config;

        server.options().accounts.fetch = [](io::HttpRequest r)
        {
            return accounts::BoundedFetch::run(std::move(r), { std::chrono::milliseconds(500), 1024 });
        };

        server.start();
        server.add("root", Role::Admin);

        const auto work = [&]
        {
            UPDRAFT_COMPARE(server
                                .call("POST", "/admin/session/sso/start", "",
                                      Json()
                                          .set("challenge", base::Base64Url::encode(base::Crypto::sha256("x")))
                                          .set("redirect_uri", server.redirect()))
                                .status,
                            503);
        };

        std::thread waiting(work);
        const auto t0 = std::chrono::steady_clock::now();

        server.token("root");
        REQUIRE(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(1000));
        waiting.join();
        slow.delayMs = 0;

        // a redirect is no answer
        io::HttpRequest request;
        request.url =
            slow.issuer() + "/authorize?client_id=updraft&response_type=code&redirect_uri=http://127.0.0.1:1/x";
        const auto result = accounts::BoundedFetch::run(std::move(request), {});

        UPDRAFT_COMPARE(result.status, 0);
        UPDRAFT_COMPARE(result.error, std::string("a redirect"));
    }

    void someoneDisabledAtTheProviderLosesAccess()
    {
        Company company;
        const std::string token = company.signIn().body["token"].asString();

        const auto renew = [&](const std::string& t)
        {
            return company.s.call("POST", "/admin/session/renew", t);
        };

        company.s.clock += 14 * 60;
        UPDRAFT_COMPARE(company.s.call("GET", "/admin/machines", token).status, 200);
        UPDRAFT_COMPARE(renew(token).body["renew_in"].asInt(), std::int64_t(900));
        company.s.clock += 15 * 60; // due: the session opens nothing until the provider was asked

        const auto due = company.s.call("GET", "/admin/machines", token);

        UPDRAFT_COMPARE(due.status, 401);
        REQUIRE(due.body["renew"].asBool());
        UPDRAFT_COMPARE(renew(token).status, 200);
        UPDRAFT_COMPARE(company.s.call("GET", "/admin/machines", token).status, 200);

        const int calls = company.idp.tokenCalls;

        for (int i = 0; i < 5; ++i)
        {
            renew(token);
        }

        UPDRAFT_COMPARE(company.idp.tokenCalls.load(), calls); // fresh enough: the provider is left alone

        // the provider is down: nothing opens, and nothing is lost either
        company.s.clock += 15 * 60;
        company.idp.raw["/token"] = "<html>";
        UPDRAFT_COMPARE(renew(token).status, 503);
        UPDRAFT_COMPARE(company.s.call("GET", "/admin/machines", token).status, 401);
        company.idp.raw.clear();
        UPDRAFT_COMPARE(renew(token).status, 200);

        // disabled there: over at the next renewal, for good
        company.idp.disabled = true;
        company.s.clock += 15 * 60;

        const auto over = renew(token);

        UPDRAFT_COMPARE(over.status, 401);
        REQUIRE(over.text.find("script") == std::string::npos); // the provider's words are not passed on
        company.idp.disabled = false;
        UPDRAFT_COMPARE(renew(token).status, 401);
        REQUIRE(company.s.happened("session-ended", "the provider refused"));
        UPDRAFT_COMPARE(company.signIn().status, 200);
    }

    void aRenewalIsCheckedLikeASignIn()
    {
        struct Case
        {
            const char* detail;
            std::function<void(FakeProvider&)> bend;
        };

        const std::vector<Case> cases =
        {
            {
                "about someone else",
                [](FakeProvider& p)
                {
                    p.person.set("sub", "person-2");
                }
            },
            {
                "in no allowed group",
                [](FakeProvider& p)
                {
                    p.person.set("groups", Json::Array{});
                }
            },
            {
                "the role changed",
                [](FakeProvider& p)
                {
                    p.person.set("groups", *Json::parse(R"(["it"])"));
                }
            },
            {
                "another issuer",
                [](FakeProvider& p)
                {
                    p.bendClaims = [](Json& j)
                    {
                        j.set("iss", "https://evil.example");
                    };
                }
            },
            {
                "no ID token",
                [](FakeProvider& p)
                {
                    p.idTokenOnRefresh = false;
                }
            },
        };

        for (const Case& k : cases)
        {
            Company company;
            const std::string token = company.signIn().body["token"].asString();

            k.bend(company.idp);
            company.s.clock += 15 * 60;
            UPDRAFT_COMPARE(company.s.call("POST", "/admin/session/renew", token).status, 401);
            REQUIRE_MESSAGE(company.s.happened("session-ended", k.detail), k.detail);
            UPDRAFT_COMPARE(company.s.call("GET", "/admin/session", token).status, 401);
        }

        Company rotating; // each refresh token works once there
        rotating.idp.rotate = true;
        const std::string token = rotating.signIn().body["token"].asString();

        for (int i = 0; i < 3; ++i)
        {
            rotating.s.clock += 15 * 60;
            UPDRAFT_COMPARE(rotating.s.call("POST", "/admin/session/renew", token).status, 200);
        }

        // The provider took the old one, and then its keys can't be read: the new one is kept, and nothing is
        // confirmed.
        rotating.idp.key = rotating.idp.published = std::make_shared<ApprovalKey>(ApprovalKey::Kind::Rsa, "k2");
        rotating.idp.raw["/keys"] = "junk";
        rotating.s.clock += 15 * 60;

        for (int i = 0; i < 2; ++i)
        {
            UPDRAFT_COMPARE(rotating.s.call("POST", "/admin/session/renew", token).status, 503);
            UPDRAFT_COMPARE(rotating.s.call("GET", "/admin/machines", token).status, 401);
        }

        rotating.idp.raw.clear();
        rotating.s.clock += 61;
        UPDRAFT_COMPARE(rotating.s.call("POST", "/admin/session/renew", token).status, 200);
        UPDRAFT_COMPARE(rotating.s.call("GET", "/admin/machines", token).status, 200);

        Company none; // without one the session is short and ends
        none.idp.giveRefresh = false;
        const auto in = none.signIn();

        REQUIRE(!in.body.contains("renew_in"));
        none.s.clock += 15 * 60;
        UPDRAFT_COMPARE(none.s.call("POST", "/admin/session/renew", in.body["token"].asString()).status, 401);
    }

    void disablingHereWorksAtOnceAndAdminsLink()
    {
        Company otherCompany;
        const std::string token = otherCompany.signIn().body["token"].asString();

        otherCompany.s.add("root", Role::Admin);

        const std::string pat = otherCompany.s.add("pat", Role::Operator);
        const std::string root = otherCompany.s.token("root");
        std::string company;

        const Json listed = otherCompany.s.call("GET", "/admin/accounts", root).body["accounts"];
        for (const Json& a : listed.array())
        {
            if (!a["issuer"].asString().empty())
            {
                company = a["id"].asString();
            }
        }

        // an address or name in common joins nothing by itself
        REQUIRE(company != pat);
        UPDRAFT_COMPARE(
            otherCompany.s.call("PUT", "/admin/accounts/" + company, root, Json().set("enabled", false)).status, 200);
        UPDRAFT_COMPARE(otherCompany.s.call("GET", "/admin/machines", token).status, 401);
        UPDRAFT_COMPARE(otherCompany.signIn().status, 401);
        UPDRAFT_COMPARE(
            otherCompany.s.call("PUT", "/admin/accounts/" + company, root, Json().set("enabled", true)).status, 200);
        UPDRAFT_COMPARE(
            otherCompany.s.call("POST", "/admin/accounts/" + pat + "/link", root, Json().set("from", company)).status,
            200);

        const auto in = otherCompany.signIn();

        UPDRAFT_COMPARE(in.body["user"].asString(), std::string("pat"));
        UPDRAFT_COMPARE(in.body["role"].asString(), std::string("operator")); // the role an admin set stays
        UPDRAFT_COMPARE(otherCompany.s.call("PUT", "/admin/accounts/" + pat, root, Json().set("unlink", true)).status,
                        200);
        UPDRAFT_COMPARE(otherCompany.s.call("GET", "/admin/session", in.body["token"].asString()).status, 401);
    }

    void companySignInOnlyKeepsAWayIn()
    {
        Company company;

        company.s.add("root", Role::Admin);
        company.s.add("local", Role::Operator);

        const std::string root = company.s.token("root");
        const std::string local = company.s.token("local");

        UPDRAFT_COMPARE(company.s.call("PUT", "/admin/settings", root, Json().set("sso_only", true)).status, 200);
        UPDRAFT_COMPARE(company.s.call("GET", "/admin/machines", local).status, 401); // existing password sessions too
        UPDRAFT_COMPARE(company.s.signIn("local").status, 403);
        UPDRAFT_COMPARE(company.s.signIn("local", "wrong password").status, 401); // only who has the password is told
        UPDRAFT_COMPARE(company.signIn().status, 200);
        UPDRAFT_COMPARE(company.s.signIn("root").status, 200); // the way in when the provider is down

        std::string id;

        const auto readRootId = [&]
        {
            id = company.s.server().accounts().store().byName("root")->id;
        };

        company.s.server().exclusively(readRootId);

        const auto method = [&](accounts::AccountAdmin& a)
        {
            return a.setEnabled(id, false, {});
        };

        REQUIRE(!company.s.admin(method).empty()); // and it stays
    }

    void signingOutEndsBothEnds()
    {
        Company company;
        const std::string token = company.signIn().body["token"].asString();
        const auto out = company.s.call("DELETE", "/admin/session", token);

        UPDRAFT_COMPARE(out.body["sign_out_url"].asString(), company.idp.issuer() + "/logout?client_id=updraft");
        UPDRAFT_TRY(company.idp.revoked == 1, 5000);
        UPDRAFT_COMPARE(company.s.call("GET", "/admin/session", token).status, 401);
    }

    // The provider would keep a sign-in open that nobody here can use.
    void whoIsNotLetInLeavesNothingOpenAtTheProvider()
    {
        Company company;

        company.idp.person.set("groups", Json::Array{});
        company.refusedFor("in no allowed group");
        UPDRAFT_TRY(company.idp.revoked == 1, 5000);

        Company bad;

        bad.idp.bendClaims = [](Json& j)
        {
            j.set("iss", "https://evil.example");
        };

        bad.refusedFor("another issuer");
        UPDRAFT_TRY(bad.idp.revoked == 1, 5000);

        Company later; // and who loses the groups later
        const std::string token = later.signIn().body["token"].asString();
        later.s.clock += 15 * 60;

        UPDRAFT_COMPARE(later.s.call("POST", "/admin/session/renew", token).status, 200);
        UPDRAFT_COMPARE(int(later.idp.revoked), 0);
        later.idp.person.set("groups", Json::Array{});
        later.s.clock += 15 * 60;
        UPDRAFT_COMPARE(later.s.call("POST", "/admin/session/renew", token).status, 401);
        UPDRAFT_TRY(later.idp.revoked == 1, 5000);
    }

    // The refresh token lies in the database sealed under the session's token, which is not in there.
    void aCopyOfTheDatabaseDoesNotOpenTheRefreshToken()
    {
        test::TempDir dir;
        const std::string file = dir.filePath("fleet.sqlite");
        Company company({}, file);
        const std::string token = company.signIn().body["token"].asString();
        std::string err;
        const auto copy = db::Database::open("sqlite://" + file, &err);
        const auto row = copy->queryRow("SELECT token_hash, refresh, account FROM auth_sessions");
        const std::string sealed = *base::Crypto::fromBase64Up(row->text(1), 32 * 1024);
        const std::string purpose = "updraft fleet: refresh token of a session";

        REQUIRE(base::Secret::open(sealed, base::Secret::deriveKey(token, purpose), row->text(2)) ==
                std::string("refresh-1"));

        const std::string raw = base::Crypto::sha256(token);

        UPDRAFT_COMPARE(base::Crypto::toHex(raw), row->text(0)); // all the database has of the token

        for (const std::string& known : { row->text(0), raw })
        {
            REQUIRE(!base::Secret::open(sealed, base::Secret::deriveKey(known, purpose), row->text(2)));
        }

        std::string old(32, '\0'); // the way it was derived at first: keyed with that very hash

        crypto_generichash(reinterpret_cast<unsigned char*>(old.data()), 32,
                           reinterpret_cast<const unsigned char*>(purpose.data()), purpose.size(),
                           reinterpret_cast<const unsigned char*>(raw.data()), raw.size());
        REQUIRE(!base::Secret::open(sealed, old, row->text(2)));
    }

    // Anonymous starts fill nothing up for others: whoever holds the most loses their own.
    void pendingSignInsAreTakenFromWhoeverHoldsMost()
    {
        Company company;
        accounts::AccountStore& store = company.s.server().accounts().store();
        accounts::AccountAdmin admin(store, {});
        std::mutex mutex;
        SsoConfig cfg = *company.s.options().accounts.sso;

        const auto exclusive = [&](const std::function<void()>& f)
        {
            std::lock_guard guard(mutex);

            f();
        };

        const auto now = [&]
        {
            return company.s.clock.load();
        };

        const auto clock = [&]
        {
            return std::chrono::milliseconds(company.s.clock.load() * 1000);
        };

        accounts::SsoSignIn sso(cfg, {}, store, admin, exclusive, now, clock);
        using Outcome = accounts::SignInMethod::Outcome;

        const auto start = [&](const std::string& network, const std::string& site, std::string* state = nullptr)
        {
            std::atomic<int> got{ -1 };
            const Json body = Json()
                                  .set("challenge", base::Base64Url::encode(base::Crypto::sha256("v")))
                                  .set("redirect_uri", company.s.redirect());

            const auto startSignIn = [&]
            {
                const auto err = [&](const accounts::SsoSignIn::Started& x)
                {
                    if (state)
                    {
                        *state = x.state;
                    }

                    got = int(x.outcome);
                };

                sso.start({ body, network, network, site }, err);
            };

            exclusive(startSignIn);

            while (got < 0)
            {
                std::this_thread::yield();
            }

            return Outcome(got.load());
        };

        // still open: a wrong verifier is what is wrong with it, not the state
        const auto alive = [&](const std::string& state)
        {
            std::string detail;

            const auto finishSignIn = [&]
            {
                const auto done = [&](const accounts::SignInMethod::Result& r)
                {
                    detail = r.detail;
                };

                sso.verify(
                    { Json().set("state", state).set("code", "x").set("verifier", std::string(43, 'x')), "n", "n" },
                    done);
            };

            exclusive(finishSignIn);
            return detail == "wrong PKCE verifier";
        };

        std::string owner;
        std::string more;

        REQUIRE(start("owner", "owner", &owner) == Outcome::Ok);

        for (int i = 0; i < 130; ++i)
        {
            for (int k = 0; k < 4; ++k)
            {
                REQUIRE(start("n" + std::to_string(i), "n" + std::to_string(i)) == Outcome::Ok); // 520, over the 500
            }
        }

        REQUIRE(alive(owner));
        REQUIRE(start("late", "late", &more) == Outcome::Ok);
        REQUIRE(alive(more));

        // one /48 with a new /64 each time counts as one
        std::string first;

        REQUIRE(start("s0", "site", &first) == Outcome::Ok);

        for (int i = 1; i <= 20; ++i)
        {
            REQUIRE(start("s" + std::to_string(i), "site") == Outcome::Ok);
        }

        REQUIRE(!alive(first));
        REQUIRE(alive(owner));

        int refused = 0;

        for (int i = 0; i < 100; ++i)
        {
            refused += start("t" + std::to_string(i), "site") == Outcome::TooMany;
        }

        REQUIRE(refused > 50);
    }

    void aRenewalAsksForTheSecondFactorToo()
    {
        const auto needs = [](SsoConfig& x)
        {
            x.requireSecondFactor = true;
        };

        const auto renewed = [](Company& c, const std::function<void(Json&)>& bend)
        {
            const std::string token = c.signIn().body["token"].asString();

            c.idp.bendClaims = bend;
            c.s.clock += 15 * 60;
            return c.s.call("POST", "/admin/session/renew", token).status;
        };

        Company says(needs);
        Company silent(needs);

        const auto renewBy = [](Json& j)
        {
            j.set("amr", *Json::parse(R"(["pwd"])"));
        };

        UPDRAFT_COMPARE(renewed(says, renewBy), 401);
        REQUIRE(says.s.happened("session-ended", "no second factor"));

        const auto dropMethods = [](Json& j)
        {
            j.erase("amr");
        };

        UPDRAFT_COMPARE(renewed(silent, dropMethods),
                        200); // the first token said so

        // a session from before the owner asked for it, whose sign-in named none
        Company before(needs);
        const std::string token = before.signIn().body["token"].asString();

        const auto setPasswordSession = [&]
        {
            REQUIRE(before.s.server().accounts().store().db().execute("UPDATE auth_sessions SET amr = 'pwd'"));
        };

        before.s.server().exclusively(setPasswordSession);

        before.idp.bendClaims = [](Json& j)
        {
            j.erase("amr");
        };

        before.s.clock += 15 * 60;
        UPDRAFT_COMPARE(before.s.call("POST", "/admin/session/renew", token).status, 401);
    }

    // A new password does not turn a company session into one the provider has no say over.
    void aCompanySessionStaysOneAfterAPasswordChange()
    {
        Company company;
        const std::string pat = company.s.add("pat", Role::Viewer);

        company.s.enroll(company.s.token("pat"));

        const std::string from =
            company.s.server().accounts().store().byName(company.signIn().body["user"].asString())->id;

        const auto method = [&](accounts::AccountAdmin& a)
        {
            return a.link(pat, from, { "tests", "" });
        };

        REQUIRE(company.s.admin(method).empty());

        const auto in = company.signIn();
        const std::string token = in.body["token"].asString();

        company.s.clock += 60;

        const auto changed =
            company.s.call("POST", "/admin/session/password", token,
                           Json().set("current", AccountsServer::kPassword).set("new", "another made up one"));

        REQUIRE_MESSAGE(changed.status == 200, changed.text.c_str());
        UPDRAFT_COMPARE(changed.body["method"].asString(), std::string("sso"));
        UPDRAFT_COMPARE(changed.body["expires"].asString(), in.body["expires"].asString());
        UPDRAFT_COMPARE(changed.body["renew_in"].asInt(), std::int64_t(840));
        UPDRAFT_COMPARE(company.s.call("GET", "/admin/session", token).status, 401);

        const std::string next = changed.body["token"].asString();

        company.s.clock += 15 * 60;
        UPDRAFT_COMPARE(company.s.call("GET", "/admin/machines", next).status, 401);
        UPDRAFT_COMPARE(company.s.call("POST", "/admin/session/renew", next).status,
                        200); // the refresh token came along

        {
            std::lock_guard guard(company.idp.lock);

            company.idp.disabled = true;
        }

        company.s.clock += 15 * 60;
        UPDRAFT_COMPARE(company.s.call("POST", "/admin/session/renew", next).status, 401);
    }

    void junkFinishesFillNoLog()
    {
        Company company;
        const std::size_t before = company.s.events().size();

        for (int i = 0; i < 300; ++i)
        {
            UPDRAFT_COMPARE(company.s.call("POST", "/admin/session/sso/finish", "", Json().set("state", "junk")).status,
                            401);
        }

        REQUIRE(company.s.events().size() - before <= 21);
        company.s.clock += 601;
        company.s.call("GET", "/admin/sign-in", "");
        REQUIRE_MESSAGE(company.s.events().back().detail == "280 more refused tries, not listed one by one",
                        company.s.events().back().detail.c_str());
    }

    void theDatabaseHoldsNoUsableRefreshToken()
    {
        test::TempDir dir;
        const std::string file = dir.filePath("fleet.sqlite");
        std::string token;

        {
            Company company({}, file);

            token = company.signIn().body["token"].asString();

            const auto session = company.s.server().accounts().store().sessionByToken(token);

            REQUIRE(!session->refresh.empty());
        }

        std::string stored;

        for (const char* part : { "", "-wal" })
        {
            stored += base::Fs::readFile(file + part, 1 << 26, nullptr).value_or("");
        }

        REQUIRE(stored.find("refresh-1") == std::string::npos);
        REQUIRE(stored.find(token) == std::string::npos);
    }

    void theConfigIsStrict()
    {
        const auto why = [](const std::string& text)
        {
            SsoConfig config;
            std::string otherText;

            return SsoConfig::parse(*Json::parse(text), &config, &otherText) ? std::string() : otherText;
        };

        const std::string base =
            R"("name":"X","public_url":"https://fleet.example","issuer":"https://idp.example","client_id":"u")";

        UPDRAFT_COMPARE(
            why("{" + base +
                R"(,"group_roles":{"it":"admin"},"client_secret":"made-up","redirect_ports":[8765],"scopes":["openid"],"session_minutes":10,"groups_claim":"roles"})"),
            std::string());
        UPDRAFT_COMPARE(
            why("{" + base +
                R"(,"email_domains":["Example.com"],"default_role":"viewer","hosted_domains":["example.com"],"require_second_factor":true,"second_factor_values":["mfa"],"request_amr":true})"),
            std::string());

        for (
            const std::string& bad :
            {
                "{" + base + "}",                            // nobody is let in: say who
                "{" + base + R"(,"default_role":"viewer"})", // everyone at the provider
                "{" + base + R"(,"default_role":"admin","email_domains":["example.com"]})",
                "{" + base + R"(,"group_roles":{"it":"owner"}})",
                "{" + base + R"(,"group_roles":{}})",
                "{" + base + R"(,"group_roles":{"it":"admin"},"extra":1})",
                "{" + base + R"(,"group_roles":{"it":"admin"},"session_minutes":600})",
                "{" + base + R"(,"group_roles":{"it":"admin"},"scopes":["email"]})",
                "{" + base + R"(,"group_roles":{"it":"admin"},"redirect_ports":[80]})",
                "{" + base + R"(,"group_roles":{"it":"admin"},"allow_loopback_http":true})",
                std::string(
                    R"({"name":"X","public_url":"https://fleet.example","issuer":"http://idp.example","client_id":"u","group_roles":{"it":"admin"}})"),
                std::string(
                    R"({"name":"X","public_url":"https://fleet.example","issuer":"http://127.0.0.1:1","client_id":"u","group_roles":{"it":"admin"}})"),
                std::string(
                    R"({"name":"X","public_url":"https://fleet.example","issuer":"https://idp.example?x=1","client_id":"u","group_roles":{"it":"admin"}})"),
                std::string(
                    R"({"name":"X","public_url":"https://fleet.example","issuer":"https://login.microsoftonline.com/common/v2.0","client_id":"u","group_roles":{"it":"admin"}})"),
                std::string(
                    R"({"name":"X","public_url":"https://fleet.example","issuer":"https://login.microsoftonline.com/organizations/v2.0","client_id":"u","group_roles":{"it":"admin"}})"),
                std::string(
                    R"({"name":"X","public_url":"https://fleet.example","issuer":"https://login.microsoftonline.com/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0","client_id":"u","group_roles":{"it":"admin"}})"),
                std::string(
                    // no public_url
                    R"({"name":"X","issuer":"https://idp.example","client_id":"u","group_roles":{"it":"admin"}})"),
                std::string(
                    R"({"name":"X","public_url":"http://fleet.example","issuer":"https://idp.example","client_id":"u","group_roles":{"it":"admin"}})"),
                std::string(
                    R"({"name":"X","public_url":"https://fleet.example/path","issuer":"https://idp.example","client_id":"u","group_roles":{"it":"admin"}})"),
                std::string(
                    R"({"name":"X","public_url":"https://u:p@fleet.example","issuer":"https://idp.example","client_id":"u","group_roles":{"it":"admin"}})"),
                std::string("[]")
            })
        {
            REQUIRE_MESSAGE(!why(bad).empty(), bad.c_str());
        }

        UPDRAFT_COMPARE(
            why(R"({"name":"X","public_url":"https://fleet.example","issuer":"https://login.microsoftonline.com/00000000-1111-2222-3333-444444444444/v2.0","client_id":"u","group_roles":{"it":"admin"}})"),
            std::string());

#ifndef _WIN32
        test::TempDir dir;
        const std::string file = dir.filePath("server.json");
        const std::string text = "{\"sso\":{" + base + R"(,"group_roles":{"it":"admin"},"client_secret":"made-up"}})";

        std::filesystem::permissions(dir.path(), std::filesystem::perms(0700));

        std::string otherText;

        REQUIRE(base::Fs::writeFileAtomic(file, text, &otherText));

        FleetServer::Options options;

        std::filesystem::permissions(file, std::filesystem::perms(0644));
        REQUIRE(!ServerConfig::load(file, &options, &otherText)); // others could read the secret
        REQUIRE(otherText.find("client_secret") != std::string::npos);
        REQUIRE(!options.accounts.sso);
        std::filesystem::permissions(file, std::filesystem::perms(0600));
        REQUIRE_MESSAGE(ServerConfig::load(file, &options, &otherText), otherText.c_str());
        UPDRAFT_COMPARE(options.accounts.sso->clientSecret, std::string("made-up"));
#endif
    }

    void keySetsAreStrict()
    {
        const ApprovalKey rsa(ApprovalKey::Kind::Rsa, "r");
        const ApprovalKey ec(ApprovalKey::Kind::Ec, "e");
        const ApprovalKey weak(ApprovalKey::Kind::Rsa, "w", 1024);

        const auto parse = [](std::initializer_list<Json> keys, std::string* why)
        {
            Json list = Json::Array{};

            for (const Json& k : keys)
            {
                list.push(k);
            }

            return accounts::KeySet::parse(Json().set("keys", list).dump(), why);
        };

        std::string why;

        UPDRAFT_COMPARE(
            parse(
            {
                rsa.jwk(), ec.jwk(), Json().set("kty", "oct").set("k", "c2VjcmV0"),
                rsa.jwk().set("use", "enc").set("kid", "z"), rsa.jwk().set("alg", "RS512").set("kid", "y")
            },
                  &why)
                ->size(),
            std::size_t(2));
        REQUIRE(!parse({}, &why));
        REQUIRE(!parse({ rsa.jwk(), rsa.jwk() }, &why)); // one id, two keys
        REQUIRE(!parse({ weak.jwk() }, &why));
        REQUIRE(why.find("2048") != std::string::npos);
        REQUIRE(!parse({ rsa.jwk().set("e", "AQ") }, &why)); // e = 1
        REQUIRE(!parse({ rsa.jwk().set("n", "!") }, &why));
        REQUIRE(!parse({ ec.jwk().set("x", ec.jwk()["y"]) }, &why)); // not on the curve

        const auto two = parse({ rsa.jwk(), ec.jwk() }, &why);

        REQUIRE(!two->find(std::nullopt)); // which one is not a guess
        REQUIRE(two->find(std::string("e")) != nullptr);
    }
};

UPDRAFT_CASE(TstSso, signsSomeoneInByIssuerAndSubject)
UPDRAFT_CASE(TstSso, anAdminOfTheCompanyMayApprove)
UPDRAFT_CASE(TstSso, anEcKeyWorksToo)
UPDRAFT_CASE(TstSso, aClientSecretGoesToTheProviderOnly)
UPDRAFT_CASE(TstSso, badTokensAreRefusedOneByOne)
UPDRAFT_CASE(TstSso, badSignaturesAreRefusedOneByOne)
UPDRAFT_CASE(TstSso, theProvidersKeysMayChange)
UPDRAFT_CASE(TstSso, whoGetsInIsDecidedByVerifiedClaims)
UPDRAFT_CASE(TstSso, theStartMustAskForARedirectToThisMachine)
UPDRAFT_CASE(TstSso, aStolenCodeIsWorthNothing)
UPDRAFT_CASE(TstSso, twoSignInsAtOnceStayApart)
UPDRAFT_CASE(TstSso, aProviderThatIsDownSlowOrTalksNonsense)
UPDRAFT_CASE(TstSso, someoneDisabledAtTheProviderLosesAccess)
UPDRAFT_CASE(TstSso, aRenewalIsCheckedLikeASignIn)
UPDRAFT_CASE(TstSso, disablingHereWorksAtOnceAndAdminsLink)
UPDRAFT_CASE(TstSso, companySignInOnlyKeepsAWayIn)
UPDRAFT_CASE(TstSso, signingOutEndsBothEnds)
UPDRAFT_CASE(TstSso, whoIsNotLetInLeavesNothingOpenAtTheProvider)
UPDRAFT_CASE(TstSso, theDatabaseHoldsNoUsableRefreshToken)
UPDRAFT_CASE(TstSso, aCopyOfTheDatabaseDoesNotOpenTheRefreshToken)
UPDRAFT_CASE(TstSso, pendingSignInsAreTakenFromWhoeverHoldsMost)
UPDRAFT_CASE(TstSso, aRenewalAsksForTheSecondFactorToo)
UPDRAFT_CASE(TstSso, aCompanySessionStaysOneAfterAPasswordChange)
UPDRAFT_CASE(TstSso, junkFinishesFillNoLog)
UPDRAFT_CASE(TstSso, theConfigIsStrict)
UPDRAFT_CASE(TstSso, keySetsAreStrict)
