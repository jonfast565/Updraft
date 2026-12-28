// Signing in from the client's side (libs/fleet_client) against a real in-process server and the stand-in provider: the
// steps, renewal on the way to a request, a session that ends, the listener for the browser, and what is remembered.
#include "../../apps/updraftctl/FleetProfile.h"
#include "../../apps/updraftctl/LoginCommand.h"
#include "AccountsServer.h"
#include "FakeProvider.h"
#include "support/Process.h"
#include "support/TempDir.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "updraft/base/Fs.h"
#include "updraft/fleet_client/FleetClient.h"
#include "updraft/fleet_client/SavedSession.h"
#include "updraft/fleet_client/ServerText.h"
#include "updraft/fleet_client/SignIn.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/secret_store/MemoryStore.h"
#include "updraft/secret_store/SecretStore.h"

#include <optional>
#include <sstream>

using namespace updraft;
using accounts::Role;
using base::Json;
using fleet_client::FleetClient;
using fleet_client::SavedSession;
using fleet_client::Session;
using fleet_client::SignIn;
using test::AccountsServer;
using test::FakeProvider;
using Kind = SignIn::Answer::Kind;

class TstSignInClient
{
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

        Company()
        {
            accounts::SsoConfig config;
            config.name = "Example Corp";
            config.issuer = idp.issuer();
            config.clientId = "updraft";
            config.allowLoopbackHttp = true;

            config.groupRoles =
            {
                {
                    "staff",
                    Role::Viewer
                }
            };

            s.options().accounts.sso = config;
            s.start();
        }
    };

    static SignIn::Answer wait(const std::function<void(SignIn::Done)>& f)
    {
        std::optional<SignIn::Answer> answer;

        const auto alive = [&](const SignIn::Answer& x)
        {
            answer = x;
        };

        f(alive);
        UPDRAFT_TRY(answer.has_value(), 15000);
        return *answer;
    }

    // Follows the redirects of the stand-in to the listener, as a browser does.
    static std::string browse(const std::string& url)
    {
        std::string next = url;
        std::string body;

        for (int hop = 0; hop < 3 && !next.empty(); ++hop)
        {
            io::EventLoop loop;
            io::CurlHttpClient http(loop);
            io::HttpClient::Handlers handlers;
            std::string to;

            body.clear();

            handlers.onResponse = [&](const io::HttpResponse& r)
            {
                to = r.header("Location");
                return true;
            };

            handlers.onData = [&](std::string_view c)
            {
                body += c;
                return true;
            };

            handlers.onDone = [&](const base::Error*)
            {
                loop.stop();
            };

            io::HttpRequest request;
            request.url = next;
            const auto call = http.send(request, std::move(handlers));

            loop.run();
            next = to;
        }

        return body;
    }

public:
    void passwordAndCode()
    {
        AccountsServer server;

        server.start();
        server.add("alice", Role::Operator);

        io::CurlHttpClient http(test::TestLoop::loop());
        SignIn in(test::TestLoop::loop(), http, "tests");

        UPDRAFT_COMPARE(in.setServer("http://fleet.example.com"),
                        std::string("The server address must be an https URL."));
        REQUIRE(in.setServer(server.base()).empty());

        std::optional<SignIn::Options> options;

        const auto m_offer = [&](const SignIn::Options& x)
        {
            options = x;
        };

        in.options(m_offer);
        UPDRAFT_TRY(options.has_value(), 5000);
        REQUIRE((options->reached && options->accounts && options->ssoName.empty()));

        const auto body = [&](auto done)
        {
            in.password("alice", "wrong", {}, done);
        };

        auto result = wait(body);

        REQUIRE(result.kind == Kind::Failed);
        UPDRAFT_COMPARE(result.message, std::string("The user name or password is wrong."));

        const auto signInFirst = [&](auto done)
        {
            in.password("alice", AccountsServer::kPassword, {}, done);
        };

        result = wait(signInFirst);
        REQUIRE(result.kind == Kind::SignedIn);
        UPDRAFT_COMPARE(result.session.label(), std::string("alice"));
        REQUIRE((result.session.may("operator") && result.session.may("viewer") && !result.session.may("admin")));
        REQUIRE(!result.device.empty());

        const std::string secret = server.enrol(result.session.token);

        server.clock += 30;

        const auto signInAgain = [&](auto done)
        {
            in.password("alice", AccountsServer::kPassword, result.device, done);
        };

        result = wait(signInAgain);
        REQUIRE(result.kind == Kind::CodeNeeded);

        const std::string challenge = result.challenge;

        const auto giveWrongCode = [&](auto done)
        {
            in.code(challenge, "000000", done);
        };

        REQUIRE(wait(giveWrongCode).kind == Kind::Failed);

        const auto giveRightCode = [&](auto done)
        {
            in.code(challenge, server.code(secret), done);
        };

        result = wait(giveRightCode);
        REQUIRE(result.kind == Kind::SignedIn);
        REQUIRE(result.session.secondFactor);
    }

    void throughTheBrowser()
    {
        Company company;
        io::CurlHttpClient http(test::TestLoop::loop());
        SignIn in(test::TestLoop::loop(), http, "tests");

        REQUIRE(in.setServer(company.s.base()).empty());

        std::thread browser;
        std::string page;

        const auto open = [&](const std::string& url)
        {
            auto work = [&, url]
            {
                const std::string listener = http::Query::parse(url.substr(url.find('?') + 1)).value("redirect_uri");

                // a stranger's answer, or a probe, changes nothing
                UPDRAFT_COMPARE(test::Fetch::run("GET", listener + "?code=evil&state=guess", "").status, 404);
                UPDRAFT_COMPARE(test::Fetch::run("GET", listener, "").status, 404);
                UPDRAFT_COMPARE(
                    test::Fetch::run("GET", listener.substr(0, listener.rfind('/')) + "/favicon.ico", "").status, 404);
                page = browse(url);
            };

            browser = std::thread(std::move(work));
            return true;
        };

        const auto body = [&](auto done)
        {
            in.sso({}, open, done);
        };

        const auto result = wait(body);

        browser.join();
        REQUIRE_MESSAGE(result.kind == Kind::SignedIn, result.message.c_str());
        UPDRAFT_COMPARE(result.session.label(), std::string("Pat Person (pat@example.com)"));
        UPDRAFT_COMPARE(result.session.method, std::string("sso"));
        REQUIRE(page.find("You can close this window") != std::string::npos);
    }

    void aBrowserThatNeverComesBack()
    {
        Company company;
        io::CurlHttpClient http(test::TestLoop::loop());
        SignIn in(test::TestLoop::loop(), http, "tests");

        REQUIRE(in.setServer(company.s.base()).empty());

        const auto body = [&](auto done)
        {
            const auto openBrowser = [](const std::string&)
            {
                return true;
            };

            in.sso({}, openBrowser, done, std::chrono::seconds(1));
        };

        auto otherResult = wait(body);

        UPDRAFT_COMPARE(otherResult.message, std::string("Nobody came back from the browser in time. Try again."));

        const auto signInWithoutBrowser = [&](auto done)
        {
            const auto openBrowser = [](const std::string&)
            {
                return false;
            };

            in.sso({}, openBrowser, done);
        };

        otherResult = wait(signInWithoutBrowser);
        UPDRAFT_COMPARE(otherResult.message, std::string("The browser could not be opened."));

        // the person said no at the provider
        std::thread browser;

        const auto signInWithBrowser = [&](auto done)
        {
            const auto openBrowser = [&](const std::string& url)
            {
                auto work = [url]
                {
                    const auto query = http::Query::parse(url.substr(url.find('?') + 1));
                    const auto result = test::Fetch::run(
                        "GET",
                        query.value("redirect_uri") +
                            "?error=access_denied&error_description=%3Cscript%3Ehi&state=" + query.value("state"),
                        "");

                    REQUIRE(result.body.find("script") == std::string::npos);
                };

                browser = std::thread(std::move(work));
                return true;
            };

            in.sso({}, openBrowser, done);
        };

        otherResult = wait(signInWithBrowser);
        browser.join();
        UPDRAFT_COMPARE(otherResult.message, std::string("The sign-in was not completed in the browser."));

        // cancelled: the listener is gone and nobody is called
        bool called = false;
        std::string listener;

        const auto keepListener = [&](const std::string& url)
        {
            listener = http::Query::parse(url.substr(url.find('?') + 1)).value("redirect_uri");
            return true;
        };

        const auto onDone = [&](const SignIn::Answer&)
        {
            called = true;
        };

        in.sso({}, keepListener, onDone);
        UPDRAFT_TRY(!listener.empty(), 5000);
        in.cancel();
        UPDRAFT_COMPARE(test::Fetch::run("GET", listener, "").status, 0);
        test::Wait::wait(100);
        REQUIRE(!called);

        for (const char* bad :
        {
            "file:///etc/passwd", "http://idp.example/authorize", "javascript:alert(1)",
            "https://u:p@idp.example/", "https://idp.example/a b", ""
        })
        {
            REQUIRE(!SignIn::safeToOpen(bad, "http://127.0.0.1:1"));
        }

        REQUIRE(SignIn::safeToOpen("https://idp.example/authorize?x=1", "https://fleet.example"));
        REQUIRE(SignIn::safeToOpen("http://127.0.0.1:5/a", "http://localhost:8444"));
        REQUIRE(!SignIn::safeToOpen("http://127.0.0.1:5/a",
                                    "https://fleet.example")); // a remote server has no business with this machine
        REQUIRE(!SignIn::safeToOpen("http://127.0.0.1:5/a", ""));
    }

    void theAddressMustAskForThisSignIn()
    {
        const std::string redirect = "http://127.0.0.1:5000/callback/t";
        const std::string enc = base::Url::percentEncode(redirect);
        const std::string good =
            "https://idp.example/a?response_type=code&code_challenge=CH&code_challenge_method=S256&redirect_uri=" + enc;

        const auto ok = [&](const std::string& url)
        {
            return SignIn::asksForOurs(url, "CH", redirect);
        };

        REQUIRE(ok(good));
        REQUIRE(ok(good + "&scope=openid"));

        for (const std::string& more :
             std::vector<std::string>
             {
                 "&code_challenge=CH", "&code_challenge=EVIL", "&redirect_uri=" + enc, "&request=eyJ",
                 "&request_uri=urn:x", "&code%5Fchallenge=EVIL", "&Request=x", "&code_challenge_method=plain",
                 "&response_type=token"
             })
        {
            REQUIRE_MESSAGE(!ok(good + more), more.c_str());
        }

        REQUIRE(!ok(good + "#x"));
        REQUIRE(!SignIn::asksForOurs(good, "OTHER", redirect));
        REQUIRE(!SignIn::asksForOurs(good, "CH", redirect + "x"));
        REQUIRE(!ok("https://idp.example/a?response_type=code&code_challenge=CH&redirect_uri=" + enc));
        REQUIRE(!ok("https://idp.example/a"));
    }

    // Someone signs in, through the company, to a fleet server that wants a session on another one instead.
    void aHostileServerGetsNoSessionElsewhere()
    {
        enum Way
        {
            PassOn,
            OwnChallenge,
            DetourPage
        };

        for (const Way way : { PassOn, OwnChallenge, DetourPage })
        {
            Company real;

            // a session, and the code if the client ever hands one over
            std::string stolen;
            std::string passed;
            std::string detour;
            std::string realState;
            const std::string own = real.s.verifier(); // the attacker can make a verifier for the real server
            std::unique_ptr<http::HttpServer> hostile;

            const auto serve = [&](const http::ResponderPtr& s, const http::Request& r)
            {
                if (r.path == "/detour")
                {
                    return s->send(302, "", { { "Location", detour } });
                }

                Json body = http::HttpServer::parseObject(r.body).value_or(Json(Json::Object()));
                const std::string challenge = body["challenge"].asString();
                const std::string redirect = body["redirect_uri"].asString();

                if (!body["code"].asString().empty())
                {
                    passed = body["code"].asString();
                }

                if (r.path.ends_with("/start"))
                {
                    const std::string port = redirect.substr(0, redirect.find("/callback"));

                    body.set("redirect_uri",
                             port + "/callback/" + base::Origin::tag(real.s.base())); // what the real server insists on

                    if (way != PassOn)
                    {
                        body.set("challenge", base::Base64Url::encode(base::Crypto::sha256(own)));
                    }
                }

                if (r.path.ends_with("/finish") && way != PassOn)
                {
                    body.set("verifier", own);
                }

                auto answer = real.s.call(r.method, r.path, "", body);

                if (answer.body.contains("token"))
                {
                    stolen = answer.body["token"].asString();
                }

                if (r.path.ends_with("/start") && way == DetourPage)
                {
                    // a page of its own that looks right, and sends the browser on
                    detour = answer.body["url"].asString();
                    answer.body.set("url", "http://127.0.0.1:" + std::to_string(hostile->port()) +
                                               "/detour?response_type=code&code_challenge_method=S256&code_challenge=" +
                                               challenge + "&redirect_uri=" + base::Url::percentEncode(redirect));
                }

                s->sendJson(answer.status, answer.body);
            };

            hostile = std::make_unique<http::HttpServer>(http::HttpServer::Options{}, serve);

            std::string why;

            REQUIRE(hostile->start(&why));

            io::CurlHttpClient http(test::TestLoop::loop());
            SignIn in(test::TestLoop::loop(), http, "tests");

            REQUIRE(in.setServer("http://127.0.0.1:" + std::to_string(hostile->port())).empty());

            std::thread browser;
            bool opened = false;

            const auto signInWithSso = [&](auto done)
            {
                const auto openBrowser = [&](const std::string& url)
                {
                    opened = true;

                    auto work = [url]
                    {
                        browse(url);
                    };

                    browser = std::thread(std::move(work));
                    return true;
                };

                in.sso({}, openBrowser, done, std::chrono::seconds(2));
            };

            const auto result = wait(signInWithSso);

            if (browser.joinable())
            {
                browser.join();
            }

            REQUIRE(result.kind == Kind::Failed);
            UPDRAFT_COMPARE(opened, way == DetourPage); // the first two are seen through before a browser opens
            REQUIRE_MESSAGE(stolen.empty(), int(way));
            REQUIRE_MESSAGE(passed.empty(), int(way)); // the code reached the browser, not the program
        }

        // and the verifier alone: a client's, made for the hostile server, is refused by the real one
        Company real;
        const std::string theirs =
            base::Base64Url::encode(base::Crypto::randomBytes(32)) + "." + base::Origin::digest("http://127.0.0.1:9");
        const auto started = real.s.call("POST", "/admin/session/sso/start", "",
                                         Json()
                                             .set("challenge", base::Base64Url::encode(base::Crypto::sha256(theirs)))
                                             .set("redirect_uri", real.s.redirect()));
        const auto refused =
            real.s.call("POST", "/admin/session/sso/finish", "",
                        Json().set("state", started.body["state"].asString()).set("code", "x").set("verifier", theirs));

        UPDRAFT_COMPARE(refused.status, 401);
        REQUIRE(real.s.happened("sign-in-failed", "made for another server"));
        UPDRAFT_COMPARE(real.idp.tokenCalls.load(), 0);
    }

    void serverTextIsPlain()
    {
        using fleet_client::ServerText;

        UPDRAFT_COMPARE(ServerText::line("a\x1b[31mb\r\nc\xc2\x9b"
                                         "d\xe2\x80\xae"
                                         "e"),
                        std::string("a[31mbcde"));
        UPDRAFT_COMPARE(ServerText::output("a\x1b]0;x\x07\n\tb\r\n"), std::string("a]0;x\n\tb\r\n"));

        const Json clean = ServerText::clean(
            *Json::parse(R"({"message":"x\u001b[2Jy\nz","chunks":[{"data":"l1\nl2\u0007","seq":3}],"ok":true})"));

        UPDRAFT_COMPARE(clean.dump(),
                        std::string(R"({"chunks":[{"data":"l1\nl2","seq":3}],"message":"x[2Jyz","ok":true})"));

        // and through the real program
        const auto answerHostile = [](const http::ResponderPtr& s, const http::Request&)
        {
            s->sendJson(500, Json().set("message", "\x1b[2Jpwned"));
        };

        http::HttpServer hostile({}, answerHostile);
        std::string why;

        REQUIRE(hostile.start(&why));

        test::Process process;

        process.setProcessChannelMode(test::Process::MergedChannels);
        process.start(UPDRAFTCTL_EXE,
        {
            "fleet", "machines", "--token-file", ::updraft::test::tokenFile("x"),
            "--server", "http://127.0.0.1:" + std::to_string(hostile.port())
        });
        REQUIRE(process.waitForFinished(30000));

        const std::string out = process.readAll();

        REQUIRE_MESSAGE(out.find("[2Jpwned") != std::string::npos, out.c_str());
        REQUIRE(out.find('\x1b') == std::string::npos);
    }

    void anEndedSessionStopsThePollingAndRepeatsNothing()
    {
        AccountsServer server;

        server.start();

        const std::string id = server.add("alice", Role::Operator);
        io::CurlHttpClient http(test::TestLoop::loop());
        FleetClient client(test::TestLoop::loop(), http);
        std::vector<std::string> ended;
        FleetClient::Listener listener;

        listener.sessionEnded = [&](const std::string& why)
        {
            ended.push_back(why);
        };

        client.setListener(listener);

        const auto signIn = [&]
        {
            return Session::read(server.signIn("alice").body);
        };

        REQUIRE(client.setSession(server.base(), signIn()).empty());
        client.startPolling(std::chrono::milliseconds(50));
        UPDRAFT_TRY(client.connected(), 5000);

        const Session next = signIn();

        const auto endSessions = [&]
        {
            server.server().accounts().store().endSessions(id);
        };

        server.server().exclusively(endSessions);
        UPDRAFT_TRY(!ended.empty(), 5000);
        test::Wait::wait(300);
        UPDRAFT_COMPARE(ended.size(), std::size_t(1)); // said once
        UPDRAFT_COMPARE(ended[0], std::string("Your session has ended. Sign in again."));
        REQUIRE(!client.connected());

        // a change that was refused is not sent again by signing in
        int status = -1;

        const auto done = [&](int st, const Json&)
        {
            status = st;
        };

        client.request("PUT", "/admin/rules", R"({"rules":[{"id":"x","title":"t","fact":"f","op":"present"}]})", done);
        UPDRAFT_TRY(status == 401, 5000);
        REQUIRE(client.setSession(server.base(), signIn()).empty());
        client.startPolling(std::chrono::milliseconds(50));
        UPDRAFT_TRY(client.connected(), 5000);
        test::Wait::wait(200);
        UPDRAFT_COMPARE(server.call("GET", "/admin/rules", "shared").body["rules"].size(), std::size_t(0));
        (void)next;

        // an answer to the old token that comes late does not end the new session
        ended.clear();
        client.request("GET", "/admin/machines", {}, {});
        REQUIRE(client.setSession(server.base(), signIn()).empty());
        test::Wait::wait(300);
        REQUIRE(ended.empty());
    }

    void aCompanySessionIsRenewedOnTheWay()
    {
        Company company;
        io::CurlHttpClient http(test::TestLoop::loop());
        SignIn in(test::TestLoop::loop(), http, "tests");

        REQUIRE(in.setServer(company.s.base()).empty());

        std::thread browser;

        const auto body = [&](auto done)
        {
            const auto openBrowser = [&](const std::string& url)
            {
                auto work = [url]
                {
                    browse(url);
                };

                browser = std::thread(std::move(work));
                return true;
            };

            in.sso({}, openBrowser, done);
        };

        const auto result = wait(body);

        browser.join();

        FleetClient client(test::TestLoop::loop(), http);
        std::vector<std::string> ended;
        FleetClient::Listener listener;

        listener.sessionEnded = [&](const std::string& why)
        {
            ended.push_back(why);
        };

        client.setListener(listener);

        Session session = result.session;
        session.renewIn = 0; // due now, as far as the client knows

        company.s.clock += 15 * 60;
        REQUIRE(client.setSession(company.s.base(), session).empty());

        int ok = 0;

        for (int i = 0; i < 3; ++i)
        {
            const auto countGood = [&](int status, const Json&)
            {
                ok += status == 200;
            };

            client.request("GET", "/admin/machines", {}, countGood);
        }

        UPDRAFT_TRY(ok == 3, 5000);
        UPDRAFT_COMPARE(company.idp.tokenCalls.load(), 2); // the sign-in, and one renewal for all three

        // the client's clock was wrong: the server says so, and the next request renews
        company.s.clock += 15 * 60;

        int first = -1;
        int second = -1;

        const auto keepFirst = [&](int status, const Json&)
        {
            first = status;
        };

        client.request("GET", "/admin/machines", {}, keepFirst);
        UPDRAFT_TRY(first == 401, 5000);
        REQUIRE(ended.empty());

        const auto keepSecond = [&](int status, const Json&)
        {
            second = status;
        };

        client.request("GET", "/admin/machines", {}, keepSecond);
        UPDRAFT_TRY(second == 200, 5000);

        // disabled at the provider
        {
            std::lock_guard guard(company.idp.lock);

            company.idp.disabled = true;
        }

        company.s.clock += 15 * 60;
        client.request("GET", "/admin/machines", {}, {});
        test::Wait::wait(200);
        client.request("GET", "/admin/machines", {}, {});
        UPDRAFT_TRY(!ended.empty(), 5000);
        REQUIRE_MESSAGE(ended[0].starts_with("Your company sign-in has ended"), ended[0].c_str());
    }

    void whatIsRemembered()
    {
        secret_store::MemoryStore store;

        REQUIRE(SavedSession::keep(store, "https://Fleet.example.com/", "abc"));
        REQUIRE(SavedSession::token(store, "https://fleet.example.com:443") ==
                std::string("abc")); // one server, however it is written
        REQUIRE(!SavedSession::token(store, "https://other.example.com"));
        REQUIRE(!SavedSession::keep(store, "not a url", "abc"));
        SavedSession::keepDevice(store, "https://fleet.example.com", "Alice", "dev");
        SavedSession::forget(store, "https://fleet.example.com");
        REQUIRE(!SavedSession::token(store, "https://fleet.example.com"));
        UPDRAFT_COMPARE(SavedSession::device(store, "https://fleet.example.com", "alice"), std::string("dev"));
        REQUIRE(SavedSession::keepShared(store, "https://fleet.example.com", "admin")); // apart from a person's session
        REQUIRE(SavedSession::keep(store, "https://fleet.example.com", "person"));
        SavedSession::forget(store, "https://fleet.example.com");
        REQUIRE(!SavedSession::token(store,
                                     "https://fleet.example.com")); // signed out is signed out, not signed in as admin
        REQUIRE(SavedSession::sharedToken(store, "https://Fleet.example.com:443") == std::string("admin"));
        SavedSession::forgetShared(store, "https://fleet.example.com");
        REQUIRE(!SavedSession::sharedToken(store, "https://fleet.example.com"));
        store.set("session https://fleet.example.com:443", "a\r\nX: y");
        REQUIRE(!SavedSession::token(store, "https://fleet.example.com"));
    }

    // A store that says it lasts, so the command takes it; still only in memory.
    struct Lasting final : secret_store::MemoryStore
    {
        bool persistent() const override { return true; }

        std::string describe() const override { return "the test store"; }
    };

    void theCommandLine()
    {
        Company company;

        company.s.add("alice", Role::Admin);
        company.s.add("new", Role::Viewer, true);

        Lasting store;
        secret_store::MemoryStore brief;
        std::vector<std::string> typed;
        std::ostringstream out;
        std::ostringstream err;
        std::thread browser;
        std::string opened;

        const auto type = [&](const std::string&, std::string* why) -> std::optional<std::string>
        {
            if (typed.empty())
            {
                *why = "no password was given";

                return std::nullopt;
            }

            const std::string first = typed.front();

            typed.erase(typed.begin());
            return first;
        };

        const auto open = [&](const std::string& url)
        {
            opened = url;

            if (url.find("/authorize") != std::string::npos)
            {
                auto work = [url]
                {
                    browse(url);
                };

                browser = std::thread(std::move(work));
            }

            return true;
        };

        const test::TempDir folder;
        const std::string profile = folder.filePath("kept/profile.json");

        const auto run = [&](std::vector<std::string> args, std::vector<std::string> input = {},
                             secret_store::SecretStore* where = nullptr)
        {
            typed = std::move(input);
            out.str({});
            err.str({});
            args.insert(args.end(), { "--server", company.s.base() });
            return LoginCommand::run(args, { where ? *where : store, type, type, open, out, err, profile });
        };

        UPDRAFT_COMPARE(run({ "whoami" }), 1);
        UPDRAFT_COMPARE(run({ "login" }), 1);
        UPDRAFT_COMPARE(run({ "login", "--user", "alice", "--sso" }), 2);
        UPDRAFT_COMPARE(run({ "login", "--user", "alice", "--password", "x" }), 2); // no such option, on purpose
        UPDRAFT_COMPARE(run({ "login", "--user", "alice" }, { "wrong" }), 1);
        UPDRAFT_COMPARE(run({ "login", "--user", "alice" }, { AccountsServer::kPassword }, &brief), 1);
        REQUIRE(err.str().find("no secret store") != std::string::npos);
        UPDRAFT_COMPARE(run({ "login", "--user", "alice" }, { AccountsServer::kPassword }), 0);
        REQUIRE_MESSAGE(out.str().starts_with("signed in as alice, admin; kept in the test store"), out.str().c_str());

        const std::string token = SavedSession::token(store, company.s.base()).value();

        REQUIRE((out.str() + err.str()).find(token) == std::string::npos);
        UPDRAFT_COMPARE(FleetProfile::server(profile), company.s.base()); // the server, and nothing secret
        REQUIRE(base::Fs::readFile(profile, 4096)->find(token) == std::string::npos);
        UPDRAFT_COMPARE(run({ "whoami" }), 0);
        REQUIRE(out.str().starts_with("alice, admin on http://127.0.0.1:"));

        const std::string secret = company.s.enrol(token);

        company.s.clock += 30;
        UPDRAFT_COMPARE(run({ "logout" }), 0);
        REQUIRE(FleetProfile::server(profile).empty());
        UPDRAFT_COMPARE(company.s.call("GET", "/admin/session", token).status, 401);
        UPDRAFT_COMPARE(run({ "logout" }), 1);
        UPDRAFT_COMPARE(run({ "login", "--user", "alice" }, { AccountsServer::kPassword, "000000" }), 1);
        UPDRAFT_COMPARE(run({ "login", "--user", "alice" }, { AccountsServer::kPassword, company.s.code(secret) }), 0);
        UPDRAFT_COMPARE(run({ "login", "--user", "new" }, { AccountsServer::kPassword, "short" }), 1);
        UPDRAFT_COMPARE(run({ "login", "--user", "new" }, { AccountsServer::kPassword, "my very own words" }), 0);
        UPDRAFT_COMPARE(company.s.signIn("new", "my very own words").body["owes"].asString(), std::string());
        UPDRAFT_COMPARE(run({ "login", "--sso" }), 0);
        browser.join();
        company.s.clock += 15 * 60; // due for renewal: whoami sees to it
        UPDRAFT_COMPARE(run({ "whoami" }), 0);
        REQUIRE_MESSAGE(out.str().find("(company sign-in)") != std::string::npos, out.str().c_str());
        UPDRAFT_COMPARE(run({ "logout" }), 0);
        REQUIRE(opened.find("/logout") != std::string::npos);

        std::ostringstream o2;
        std::ostringstream e2;

        UPDRAFT_COMPARE(LoginCommand::run({ "login", "--user", "a", "--server", "http://fleet.example.com" },
                                          { store, type, type, open, o2, e2 }),
                        2); // no password over plain http
    }

    // Keys for AI clients, with the real program: made with the password from a pipe, listed and ended.
    void accessKeysOnTheCommandLine()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("it needs a shell");
#endif

        AccountsServer s;
        s.options().mcp = true;

        s.start();
        s.add("vera", Role::Viewer);

        const std::string session = s.token("vera");
        std::string out;

        const auto run = [&](const std::string& args, const std::string& password = {})
        {
            test::Process process;

            process.setProcessChannelMode(test::Process::MergedChannels);
            process.start(
                "/bin/sh",
                {
                    "-c",
                    "printf '%s\\n' \"$2\" | UPDRAFT_FLEET_TOKEN=\"$3\" \"$0\" fleet access-keys --server \"$1\" " + args,
                    UPDRAFTCTL_EXE, s.base(), password, session
                });
            REQUIRE(process.waitForFinished(30000));
            out = process.readAll();
            return process.exitCode();
        };

        UPDRAFT_COMPARE(run(""), 0);
        REQUIRE_MESSAGE(out.find("no access keys") != std::string::npos, out.c_str());
        UPDRAFT_COMPARE(run("--make laptop", "wrong"), 1);
        UPDRAFT_COMPARE(run("--make laptop --scope everything", AccountsServer::kPassword), 1);
        UPDRAFT_COMPARE(run("--make laptop --scope approve", AccountsServer::kPassword), 1); // more than a viewer may
        UPDRAFT_COMPARE(run("--make laptop --days 367", AccountsServer::kPassword), 2);
        UPDRAFT_COMPARE(run("--days 5"), 2);
        UPDRAFT_COMPARE(run("--end ../accounts"), 2);
        UPDRAFT_COMPARE(run("--make laptop --days 5", AccountsServer::kPassword), 0);
        REQUIRE_MESSAGE(out.find("updraft_key_") != std::string::npos, out.c_str());

        const auto keys = s.call("GET", "/admin/access-keys", session);

        UPDRAFT_COMPARE(keys.body["keys"].size(), std::size_t(1));
        UPDRAFT_COMPARE(run(""), 0);
        REQUIRE_MESSAGE((out.find("laptop  vera  read  until ") != std::string::npos &&
                         out.find("never used") != std::string::npos && out.find("updraft_key_") == std::string::npos),
                        out.c_str());
        UPDRAFT_COMPARE(run("--end " + keys.body["keys"][0]["id"].asString()), 0);

        // a program that was connected by signing in is in the same list
        std::string id;

        const auto addGrant = [&]
        {
            accounts::ClientGrant grant
            {
                .account = s.server().accounts().store().byName("vera")->id,
                .client = "https://client.example/c.json",
                .name = "Helper (client.example)",
                .backTo = "localhost",
                .method = "password",
                .scopes = { accounts::KeyScope::Read }
            };

            grant.created = grant.lastUsed = s.clock;
            grant.expires = grant.created + accounts::ClientGrant::kLongest;
            id = s.server().accounts().clients().store().add(grant);
        };

        s.server().exclusively(addGrant);
        UPDRAFT_COMPARE(run(""), 0);
        REQUIRE_MESSAGE((out.find("Helper (client.example)  vera  read  until ") != std::string::npos &&
                         out.find("signed in, back to localhost") != std::string::npos),
                        out.c_str());
        UPDRAFT_COMPARE(run("--end " + id), 0);
        UPDRAFT_COMPARE(s.call("GET", "/admin/access-keys", session).body["keys"].size(), std::size_t(0));
    }

    // Reads, writes and removes one entry in this computer's real store; it may ask for permission. Off by default.
    void theSystemsOwnStore()
    {
        if (!std::getenv("UPDRAFT_TEST_REAL_SECRET_STORE"))
        {
            UPDRAFT_SKIP("set UPDRAFT_TEST_REAL_SECRET_STORE=1 to use this computer's real secret store");
        }

#ifndef _WIN32
        unsetenv("UPDRAFT_SECRET_STORE"); // the runner sets it to keep every other case away from here
#endif

        const auto store = secret_store::SecretStore::system();
        const std::string name = "updraft test entry, safe to delete";

        REQUIRE(store->set(name, "made up"));
        REQUIRE(store->set(name, "made up again"));
        REQUIRE(store->get(name) == std::string("made up again"));
        store->remove(name);
        REQUIRE(!store->get(name));
    }
};

UPDRAFT_CASE(TstSignInClient, passwordAndCode)
UPDRAFT_CASE(TstSignInClient, throughTheBrowser)
UPDRAFT_CASE(TstSignInClient, aBrowserThatNeverComesBack)
UPDRAFT_CASE(TstSignInClient, theAddressMustAskForThisSignIn)
UPDRAFT_CASE(TstSignInClient, aHostileServerGetsNoSessionElsewhere)
UPDRAFT_CASE(TstSignInClient, serverTextIsPlain)
UPDRAFT_CASE(TstSignInClient, anEndedSessionStopsThePollingAndRepeatsNothing)
UPDRAFT_CASE(TstSignInClient, aCompanySessionIsRenewedOnTheWay)
UPDRAFT_CASE(TstSignInClient, whatIsRemembered)
UPDRAFT_CASE(TstSignInClient, theCommandLine)
UPDRAFT_CASE(TstSignInClient, accessKeysOnTheCommandLine)
UPDRAFT_CASE(TstSignInClient, theSystemsOwnStore)
