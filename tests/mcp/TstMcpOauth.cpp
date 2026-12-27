// Signing in to /mcp on the server's own pages (OAuth), as a browser and a program see it: the whole way, then every
// way it must be refused. No real client, provider or browser is involved.
#include "../../apps/updraft-fleet-server/OAuthDoor.h"
#include "../../apps/updraft-fleet-server/OAuthPages.h"
#include "../accounts/AccountsServer.h"
#include "../accounts/FakeProvider.h"
#include "updraft/accounts/ClientGrant.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"

using namespace updraft;
using accounts::Role;
using base::Json;
using base::Url;
using test::AccountsServer;
using test::FakeProvider;

class TstMcpOauth
{
    static constexpr const char* kClient = "https://client.example/oauth/client.json";
    static constexpr const char* kBack = "http://127.0.0.1:5000/callback";
    using Fields = std::vector<std::pair<std::string, std::string>>;

    static std::string form(const Fields& fields)
    {
        std::string out;

        for (const auto& [k, v] : fields)
        {
            out += (out.empty() ? "" : "&") + k + "=" + Url::percentEncode(v);
        }

        return out;
    }

    static bool has(const std::string& all, const std::string& part) { return all.find(part) != std::string::npos; }

    static std::string between(const std::string& all, const std::string& a, const std::string& b)
    {
        const auto from = all.find(a);

        if (from == std::string::npos)
        {
            return {};
        }

        return all.substr(from + a.size(), all.find(b, from + a.size()) - from - a.size());
    }

    struct Page
    {
        int status = 0;
        std::string body;
        io::HttpResponse head;

        // where the browser goes by itself: by a redirect, or from the last page
        std::string to() const
        {
            const std::string by = between(body, "http-equiv=\"refresh\" content=\"0;url=", "\"");
            return by.empty() ? head.header("Location") : base::Text::replaceAll(by, "&amp;", "&");
        }
    };

    static Page send(io::HttpRequest r)
    {
        Page p;
        io::EventLoop loop;
        io::CurlHttpClient http(loop);
        io::HttpClient::Handlers h;
        h.onResponse = [&](const io::HttpResponse& a)
        {
            p.status = a.status;
            p.head = a;
            return true;
        };

        h.onData = [&](std::string_view chunk)
        {
            p.body += chunk;
            return true;
        };

        h.onDone = [&](const base::Error*)
        {
            loop.stop();
        };

        const auto call = http.send(std::move(r), std::move(h));
        const auto callback = [&]
        {
            loop.stop();
        };

        loop.after(std::chrono::seconds(20), callback);
        loop.run();
        return p;
    }

    struct Bench
    {
        AccountsServer s;
        FakeProvider idp
        {
            [this]
            {
                return s.clock.load();
            }
        };
        std::mutex lock;
        accounts::BoundedFetch::Reply document
        {
            200,
            {},
            {}
        };
        std::atomic<int> fetched{ 0 };
        std::string issuer;

        Bench(bool company = false, const std::string& file = {},
              const std::function<void(accounts::SsoConfig&)>& bend = {})
            : s(file)
        {
            document.body = description().dump();
            const auto ignoreRequest = [](const http::ResponderPtr&, const http::Request&) {};
            http::HttpServer probe({}, ignoreRequest);
            std::string why;
            REQUIRE(probe.start(&why));
            issuer = "http://127.0.0.1:" + std::to_string(probe.port());
            auto& o = s.options();
            o.http.port = probe.port();
            o.mcp = true;
            o.mcpSignIn = issuer + "/";
            o.clientFetch = [this](io::HttpRequest r)
            {
                ++fetched;
                std::lock_guard g(lock);
                REQUIRE((r.publicOnly && r.url == kClient && r.method == "GET"));
                return document;
            };

            if (!company)
            {
                return;
            }

            accounts::SsoConfig c;
            c.name = "Example Corp";
            c.issuer = idp.issuer();
            c.clientId = "updraft";
            c.allowLoopbackHttp = true;
            c.publicUrl = issuer;

            c.groupRoles =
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
                bend(c);
            }

            o.accounts.sso = c;
        }

        void start()
        {
            // the port was free a moment ago
            s.start();
        }

        static Json description()
        {
            return *Json::parse(
                R"({"client_id":"https://client.example/oauth/client.json","client_name":"Helper","redirect_uris":["http://127.0.0.1/callback","https://client.example/back"],)"
                R"("grant_types":["authorization_code","refresh_token"],"token_endpoint_auth_method":"none"})");
        }

        void says(const std::string& body, int status = 200)
        {
            std::lock_guard g(lock);

            document =
            {
                status,
                body,
                {}
            };
        }

        Page post(const std::string& path, const Fields& f,
                  const std::map<std::string, std::string>& headers = {}) const
        {
            io::HttpRequest r;
            r.method = "POST";
            r.url = issuer + path;
            r.body = form(f);
            r.setHeader("Content-Type", "application/x-www-form-urlencoded");

            for (const auto& [n, v] : headers)
            {
                r.setHeader(n, v);
            }

            return send(std::move(r));
        }

        int mcp(const std::string& token, std::string* challenge = nullptr, std::string* body = nullptr,
                const std::string& ask = R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})") const
        {
            io::HttpRequest r;
            r.method = "POST";
            r.url = issuer + "/mcp";
            r.body = ask;
            r.setHeader("Content-Type", "application/json");

            if (!token.empty())
            {
                r.setHeader("Authorization", "Bearer " + token);
            }

            const Page p = send(std::move(r));

            if (challenge)
            {
                *challenge = p.head.header("WWW-Authenticate");
            }

            if (body)
            {
                *body = p.body;
            }

            return p.status;
        }
    };

    // One browser at the server, as far as this goes: it keeps cookies and doesn't follow anything by itself.
    struct Browser
    {
        Bench& b;
        std::map<std::string, std::string> cookies;
        std::string flow;

        Page get(const std::string& pathOrUrl)
        {
            io::HttpRequest r;
            r.method = "GET";
            r.url = pathOrUrl.starts_with("/") ? b.issuer + pathOrUrl : pathOrUrl;
            return keep(send(with(std::move(r))));
        }

        Page post(const std::string& path, Fields f,
                  const std::map<std::string, std::string>& headers =
                  {
                      { "Origin", "null" },
                      { "Sec-Fetch-Site", "same-origin" }
                  })
        {
            f.emplace_back("flow", flow);
            io::HttpRequest r;
            r.method = "POST";
            r.url = b.issuer + path;
            r.body = form(f);
            r.setHeader("Content-Type", "application/x-www-form-urlencoded");

            for (const auto& [n, v] : headers)
            {
                r.setHeader(n, v);
            }

            return keep(send(with(std::move(r))));
        }

        io::HttpRequest with(io::HttpRequest r) const
        {
            std::string all;

            for (const auto& [k, v] : cookies)
            {
                all += (all.empty() ? "" : "; ") + k + "=" + v;
            }

            if (!all.empty())
            {
                r.setHeader("Cookie", all);
            }

            return r;
        }

        Page keep(Page p)
        {
            const std::string c = p.head.header("Set-Cookie");
            if (!c.empty())
            {
                cookies[c.substr(0, c.find('='))] = between(c, "=", ";");
            }

            return p;
        }

        Page open(const std::string& query)
        {
            const Page p = get("/oauth/authorize?" + query);
            flow = between(p.body, "name=\"flow\" value=\"", "\"");
            return p;
        }

        // To the page a step leads to; a step that is not done yet is asked again.
        Page follow(const Page& p)
        {
            REQUIRE_MESSAGE((p.status == 303 && p.to().starts_with("/oauth/step?flow=")),
                            (std::to_string(p.status) + " " + p.to() + p.body));

            for (int i = 0; i < 200; ++i)
            {
                Page next = get(p.to());
                if (!has(next.body, "One moment"))
                {
                    return next;
                }

                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }

            return {};
        }

        Page signIn(const std::string& user, const std::string& password = AccountsServer::kPassword)
        {
            return follow(post("/oauth/sign-in", { { "user", user }, { "password", password } }));
        }
    };

    static const std::string& verifier()
    {
        static const std::string v = "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk";
        return v;
    }

    static std::string query(const Bench& b, const std::map<std::string, std::string>& change = {})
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
                kBack
            },
            {
                "state",
                "a state & more"
            },
            {
                "resource",
                b.issuer + "/mcp"
            },
            {
                "scope",
                "read"
            },
            {
                "code_challenge",
                "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"
            },
            {
                "code_challenge_method",
                "S256"
            }
        };

        for (const auto& [k, v] : change)
        {
            f[k] = v;
        }

        return form(Fields(f.begin(), f.end()));
    }

    static std::string param(const std::string& url, const std::string& name)
    {
        const auto q = url.find('?');
        return http::Query::parse(q == std::string::npos ? "" : url.substr(q + 1)).value(name);
    }

    static Fields redeeming(const Bench& b, const std::string& code)
    {
        return
        {
            { "grant_type", "authorization_code" },
            { "code", code },
            { "redirect_uri", kBack },
            { "client_id", kClient },
            { "code_verifier", verifier() },
            { "resource", b.issuer + "/mcp" }
        };
    }

    static Fields refreshing(const std::string& token)
    {
        return { { "grant_type", "refresh_token" }, { "refresh_token", token }, { "client_id", kClient } };
    }

    static Fields with(Fields f, const std::string& name, const std::string& value)
    {
        const auto matches = [&](const auto& e)
        {
            return e.first == name;
        };

        std::erase_if(f, matches);
        f.emplace_back(name, value);
        return f;
    }

    struct Tokens
    {
        int status;
        std::string access;
        std::string refresh;
        std::string error;
        std::string scope;
        std::int64_t life;
    };

    static Tokens tokens(const Page& p)
    {
        const Json j = Json::parse(p.body).value_or(Json());
        return
        {
            p.status, j["access_token"].asString(), j["refresh_token"].asString(), j["error"].asString(),
            j["scope"].asString(), j["expires_in"].asInt()
        };
    }

    static std::string allow(Browser& w, const Fields& ticks = {})
    {
        Fields f = ticks;
        f.emplace_back("decision", "allow");
        const Page p = w.post("/oauth/consent", f);
        REQUIRE_MESSAGE((p.status == 200 && p.to().starts_with(std::string(kBack) + "?code=")), (p.to() + p.body));
        return param(p.to(), "code");
    }

    // Somebody with a password, all the way.
    static Tokens connect(Bench& b, const std::string& user, const Fields& ticks = {})
    {
        Browser w
        {
            b,
            {},
            {}
        };

        w.open(query(b));
        const Page consent = w.signIn(user);
        REQUIRE_MESSAGE(has(consent.body, "Connect Helper?"), consent.body);
        const Tokens t = tokens(b.post("/oauth/token", redeeming(b, allow(w, ticks))));
        REQUIRE_MESSAGE((t.status == 200 && !t.access.empty() && !t.refresh.empty()), t.error);
        return t;
    }

    static std::size_t sessions(Bench& b)
    {
        std::size_t n = 0;
        const auto countSessions = [&]
        {
            for (const auto& a : b.s.server().accounts().store().all())
            {
                n += b.s.server().accounts().store().sessions(a.id).size();
            }
        };

        b.s.server().exclusively(countSessions);
        return n;
    }

public:
    void whatClientsReadFirst()
    {
        Bench b;
        b.start();
        std::string challenge;
        UPDRAFT_COMPARE(b.mcp({}, &challenge), 401);
        UPDRAFT_COMPARE(challenge, "Bearer resource_metadata=\"" + b.issuer +
                                       "/.well-known/oauth-protected-resource/mcp\", scope=\"read\"");
        UPDRAFT_COMPARE(b.mcp("updraft_access_" + std::string(64, 'a'), &challenge), 401);
        REQUIRE(has(challenge, "error=\"invalid_token\""));

        for (const char* path :
             { "/.well-known/oauth-protected-resource/mcp", "/.well-known/oauth-protected-resource" })
        {
            const auto a = b.s.call("GET", path, {});
            REQUIRE((a.status == 200 && a.body["resource"].asString() == b.issuer + "/mcp" &&
                     a.body["authorization_servers"][0].asString() == b.issuer &&
                     a.body["scopes_supported"].size() == 1));
        }

        const auto a = b.s.call("GET", "/.well-known/oauth-authorization-server", {});
        REQUIRE((a.body["issuer"].asString() == b.issuer &&
                 a.body["code_challenge_methods_supported"].dump() == R"(["S256"])" &&
                 a.body["token_endpoint_auth_methods_supported"].dump() == R"(["none"])"));
        REQUIRE((a.body["client_id_metadata_document_supported"].asBool() &&
                 a.body["authorization_response_iss_parameter_supported"].asBool() &&
                 !a.body.contains("registration_endpoint")));
        REQUIRE_MESSAGE(!has(a.text, "run"), a.text);
        UPDRAFT_COMPARE(b.s.call("POST", "/oauth/register", {}).status, 404);
        UPDRAFT_COMPARE(b.s.call("GET", "/oauth/token", {}).status, 405);
    }

    void offUnlessAskedFor()
    {
        AccountsServer s;
        s.options().mcp = true;
        s.start();

        for (const char* path :
             { "/oauth/authorize", "/.well-known/oauth-authorization-server", "/.well-known/oauth-protected-resource" })
        {
            UPDRAFT_COMPARE(s.call("GET", path, {}).status, 404);
        }

        std::optional<accounts::SsoConfig> none;
        REQUIRE((OAuthDoor::problem("", false, none).empty() &&
                 OAuthDoor::problem("https://fleet.example.com", true, none).empty()));
        REQUIRE((!OAuthDoor::problem("https://fleet.example.com", false, none).empty() &&
                 !OAuthDoor::problem("http://fleet.example.com", true, none).empty()));
        accounts::SsoConfig c;
        c.publicUrl = "https://other.example.com";
        REQUIRE(!OAuthDoor::problem("https://fleet.example.com", true, c).empty());
        c.publicUrl = "https://FLEET.example.com:443/";
        REQUIRE(OAuthDoor::problem("https://fleet.example.com", true, c).empty());
        FleetServer::Options o;
        o.mcpSignIn = "https://fleet.example.com";
        std::string why;
        FleetServer refused(o);
        REQUIRE((!refused.start(&why) && has(why, "--mcp")));
    }

    void theWholeWay()
    {
        Bench b;
        b.start();
        b.s.add("olga", Role::Operator);

        Browser w
        {
            b,
            {},
            {}
        };

        const Page first = w.open(query(b, { { "scope", "read private" } }));
        UPDRAFT_COMPARE(first.status, 200);
        REQUIRE((has(first.body, "client.example") && !w.flow.empty() && !has(first.body, "<script")));
        const std::string cookie = first.head.header("Set-Cookie");
        REQUIRE_MESSAGE(
            (has(cookie, "HttpOnly") && has(cookie, "SameSite=Lax") && has(cookie, "Path=/") && !has(cookie, "Domain")),
            cookie);

        for (const auto& [name, part] :
        {
            std::pair{ "Content-Security-Policy", "default-src 'none'" },
            { "Content-Security-Policy", "frame-ancestors 'none'" },
            { "X-Frame-Options", "DENY" },
            { "Cache-Control", "no-store" },
            { "Referrer-Policy", "no-referrer" },
            { "X-Content-Type-Options", "nosniff" }
        })
        {
            REQUIRE_MESSAGE(has(first.head.header(name), part), name);
        }

        UPDRAFT_COMPARE(b.fetched.load(), 0); // a stranger makes the server fetch nothing
        const Page wrong = w.signIn("olga", "not it");
        REQUIRE_MESSAGE((has(wrong.body, "role=\"alert\"") && has(wrong.body, "name=\"password\"")), wrong.body);
        const Page consent = w.signIn("olga");
        REQUIRE_MESSAGE((has(consent.body, "Connect Helper?") && has(consent.body, "client.example") &&
                         has(consent.body, "127.0.0.1") && has(consent.body, "olga (operator)")),
                        consent.body);
        REQUIRE((has(consent.body, "Any program on this computer") && has(consent.body, "may_private") &&
                 has(consent.body, "(asked for)") && has(consent.body, "may_change")));
        REQUIRE((!has(consent.body, "may_approve") && !has(consent.body, "may_run") &&
                 !has(consent.body, "may_read"))); // not hers to give; never; always on
        UPDRAFT_COMPARE(int(base::Text::split(consent.body, '\n').size()) > 0 && has(consent.body, "checked disabled"),
                        true);
        REQUIRE_MESSAGE(has(consent.head.header("Content-Security-Policy"), "form-action 'self'"),
                        consent.head.header("Content-Security-Policy"));
        const Page done = w.post("/oauth/consent", { { "decision", "allow" }, { "may_private", "on" } });
        REQUIRE((done.status == 200 && done.head.header("Location").empty() &&
                 has(done.head.header("Cache-Control"), "no-store") &&
                 has(done.head.header("Referrer-Policy"), "no-referrer")));
        UPDRAFT_COMPARE(param(done.to(), "state"), std::string("a state & more"));
        UPDRAFT_COMPARE(param(done.to(), "iss"), b.issuer);
        UPDRAFT_COMPARE(sessions(b), std::size_t(0)); // the sign-in behind it is over
        const Page got = b.post("/oauth/token", redeeming(b, param(done.to(), "code")));
        const Tokens t = tokens(got);
        REQUIRE_MESSAGE((t.status == 200 && t.scope == "read private" && t.life == 900), got.body);
        REQUIRE((t.access.starts_with("updraft_access_") && t.refresh.starts_with("updraft_refresh_") &&
                 has(got.head.header("Cache-Control"), "no-store")));
        std::string tools;
        UPDRAFT_COMPARE(b.mcp(t.access, nullptr, &tools), 200);
        REQUIRE_MESSAGE((has(tools, "list_machines") && !has(tools, "\"name\":\"run_script\"") &&
                         !has(tools, "\"name\":\"draft_script\"")),
                        tools);
        // what it does is recorded with the person and the program
        const Tokens writes = connect(b, "olga", { { "may_change", "on" } });
        std::string made;
        b.mcp(
            writes.access, nullptr, &made,
            R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"draft_script","arguments":{"interpreter":"sh","body":"echo x","reason":"A test","machines":[")" +
                std::string(AccountsServer::kMachine) + R"("],"timeout_sec":60}}})");
        REQUIRE_MESSAGE(has(made, "waiting"), made);
        b.s.add("root", Role::Admin);
        const std::string root = b.s.token("root");
        REQUIRE(has(b.s.call("GET", "/admin/audit", root).text, "olga via client Helper (client.example)"));
        REQUIRE(has(b.s.call("GET", "/admin/drafts", root).text, "olga via client Helper (client.example)"));

        // nowhere else
        for (const char* path : { "/admin/fleet", "/admin/session", "/admin/access-keys" })
        {
            UPDRAFT_COMPARE(b.s.call("GET", path, t.access).status, 401);
        }

        UPDRAFT_COMPARE(b.mcp(t.refresh), 401);
        // the page is over
        REQUIRE(has(w.post("/oauth/consent", { { "decision", "allow" } }).body, "This sign-in is over"));
        // later: renewed, for the same and no more
        b.s.clock += 901;
        UPDRAFT_COMPARE(b.mcp(t.access), 401);
        const Tokens next = tokens(b.post("/oauth/token", with(refreshing(t.refresh), "scope", "read")));
        REQUIRE((next.status == 200 && next.refresh != t.refresh && next.scope == "read private" &&
                 b.mcp(next.access) == 200));

        for (const char* more : { "read change", "read run", "read nonsense" })
        {
            UPDRAFT_COMPARE(tokens(b.post("/oauth/token", with(refreshing(next.refresh), "scope", more))).error,
                            std::string("invalid_scope"));
        }

        UPDRAFT_COMPARE(
            tokens(b.post("/oauth/token", with(refreshing(next.refresh), "scope", "private offline_access"))).status,
            200);
        REQUIRE((b.s.happened("client-connected", "Helper (client.example): read private, back to 127.0.0.1")));
    }

    void whatTheProgramIsTold()
    {
        Bench b;
        b.start();
        b.s.add("ada", Role::Admin);

        const std::vector<std::pair<std::map<std::string, std::string>, std::string>> told =
        {
            {
                { { "scope", "read run" } },
                "invalid_scope"
            },
            {
                { { "resource", "https://other.example/mcp" } },
                "invalid_target"
            },
            {
                { { "code_challenge_method", "plain" } },
                "invalid_request"
            },
            {
                { { "response_type", "token" } },
                "unsupported_response_type"
            }
        };

        for (const auto& [change, code] : told)
        {
            Browser w
            {
                b,
                {},
                {}
            };

            REQUIRE(
                has(w.open(query(b, change)).body, "name=\"password\"")); // nobody who isn't signed in is sent anywhere
            const Page p = w.signIn("ada");
            const std::string back = between(p.body, "href=\"", "\"");
            REQUIRE_MESSAGE(
                (back.starts_with(std::string(kBack) + "?error=" + code + "&amp;") && has(back, "&amp;iss=")), p.body);
            REQUIRE(has(w.post("/oauth/consent", { { "decision", "allow" } }).to(), "/oauth/step"));
        }

        Browser w
        {
            b,
            {},
            {}
        };

        w.open(query(b));
        w.signIn("ada");
        const Page no = w.post("/oauth/consent", { { "decision", "deny" } });
        REQUIRE((no.to().starts_with(std::string(kBack) + "?error=access_denied") &&
                 param(no.to(), "state") == "a state & more"));
        UPDRAFT_COMPARE(sessions(b), std::size_t(0));
    }

    // An admin with a second factor can let a program have the server sign, while the code is fresh.
    void signingTakesASecondFactor()
    {
        Bench b;
        b.start();
        b.s.add("ada", Role::Admin);
        const auto asks = [&](bool code)
        {
            auto w = std::make_unique<Browser>(Browser
            {
                b,
                {},
                {}
            });
            w->open(query(b));
            Page p = w->signIn("ada");

            if (code)
            {
                p = w->follow(w->post("/oauth/code", { { "code", b.s.freshCode("ada") } }));
            }

            return std::pair{ std::move(w), p };
        };

        auto [bare, there] = asks(false);
        REQUIRE((has(there.body, "may_change") && !has(there.body, "may_approve")));
        const Page forged = bare->post("/oauth/consent",
                                       { { "decision", "allow" }, { "may_approve", "on" } }); // whatever the form says
        REQUIRE_MESSAGE(has(bare->follow(forged).body, "second factor"), forged.to());
        b.s.enrol(b.s.token("ada"));
        auto [slow, offered] = asks(true);
        REQUIRE(has(offered.body, "may_approve"));
        const Page yes = slow->post("/oauth/consent", { { "decision", "allow" }, { "may_approve", "on" } });
        REQUIRE_MESSAGE(has(yes.body + yes.to(), "code="), yes.body);
    }

    // Commands without a person need a key that an admin made for it: no field, no order of steps and no row gets one
    // here.
    void runIsNeverGranted()
    {
        Bench b;
        b.start();
        b.s.add("ada", Role::Admin);

        Browser w
        {
            b,
            {},
            {}
        };

        w.open(query(b));
        REQUIRE(has(w.signIn("ada").body, "may_change"));
        const Page p = w.post("/oauth/consent", { { "decision", "allow" }, { "may_run", "on" } });
        REQUIRE_MESSAGE(has(w.follow(p).body, "be allowed here"), p.to());
        const auto checkNoClients = [&]
        {
            REQUIRE(b.s.server().accounts().clients().store().of("").empty());
        };

        b.s.server().exclusively(checkNoClients);
        // nor more than the role can give, whatever the form says
        b.s.add("vera", Role::Viewer);

        Browser v
        {
            b,
            {},
            {}
        };

        v.open(query(b));
        v.signIn("vera");
        REQUIRE(has(v.follow(v.post("/oauth/consent", { { "decision", "allow" }, { "may_private", "on" } })).body,
                    "Your role"));
    }

    void codesWorkOnceForWhoAsked()
    {
        Bench b;
        b.start();
        b.s.add("ada", Role::Admin);
        const auto code = [&]
        {
            Browser w
            {
                b,
                {},
                {}
            };

            w.open(query(b));
            w.signIn("ada");
            return allow(w);
        };

        const std::vector<std::pair<std::string, std::string>> wrong =
        {
            {
                "code_verifier",
                ""
            },
            {
                "code_verifier",
                std::string(43, 'a')
            },
            {
                "redirect_uri",
                "http://127.0.0.1:5001/callback"
            },
            {
                "client_id",
                "https://other.example/c.json"
            }
        };

        for (const auto& [name, value] : wrong)
        {
            const std::string c = code();
            UPDRAFT_COMPARE(tokens(b.post("/oauth/token", with(redeeming(b, c), name, value))).error,
                            std::string("invalid_grant"));
            UPDRAFT_COMPARE(tokens(b.post("/oauth/token", redeeming(b, c))).error,
                            std::string("invalid_grant")); // it is burnt
        }

        UPDRAFT_COMPARE(
            tokens(b.post("/oauth/token", with(redeeming(b, code()), "resource", "https://other.example/mcp"))).error,
            std::string("invalid_target"));
        const std::string late = code();
        b.s.clock += 61;
        UPDRAFT_COMPARE(tokens(b.post("/oauth/token", redeeming(b, late))).error, std::string("invalid_grant"));
        // a second use ends what the first one got
        const std::string twice = code();
        const Tokens t = tokens(b.post("/oauth/token", redeeming(b, twice)));
        UPDRAFT_COMPARE(b.mcp(t.access), 200);
        UPDRAFT_COMPARE(tokens(b.post("/oauth/token", redeeming(b, twice))).error, std::string("invalid_grant"));
        REQUIRE((b.mcp(t.access) == 401 &&
                 tokens(b.post("/oauth/token", refreshing(t.refresh))).error == "invalid_grant" &&
                 b.s.happened("client-ended", "used twice")));
        // the account changed between the page and the program
        const std::string stale = code();
        std::string id;
        const auto readId = [&]
        {
            id = b.s.server().accounts().store().byName("ada")->id;
        };

        b.s.server().exclusively(readId);
        b.s.add("root", Role::Admin);
        const auto method = [&](accounts::AccountAdmin& a)
        {
            return a.setRole(id, Role::Viewer, { "test", "" });
        };

        REQUIRE(b.s.admin(method).empty());
        UPDRAFT_COMPARE(tokens(b.post("/oauth/token", redeeming(b, stale))).error, std::string("invalid_grant"));
        // forms that are none
        UPDRAFT_COMPARE(b.post("/oauth/token", redeeming(b, "x"), { { "Origin", b.issuer } }).status, 403);
        UPDRAFT_COMPARE(b.post("/oauth/token", redeeming(b, "x"), { { "Authorization", "Basic eDp5" } }).status, 401);
        UPDRAFT_COMPARE(tokens(b.post("/oauth/token", with(redeeming(b, "x"), "client_secret", "s"))).error,
                        std::string("invalid_client"));
        UPDRAFT_COMPARE(tokens(b.post("/oauth/token", { { "grant_type", "password" } })).error,
                        std::string("unsupported_grant_type"));
        UPDRAFT_COMPARE(
            tokens(b.post("/oauth/token", redeeming(b, "x"), { { "Content-Type", "application/json" } })).error,
            std::string("invalid_request"));
    }

    void aCopiedRefreshTokenEndsAll()
    {
        Bench b;
        b.start();
        b.s.add("ada", Role::Admin);
        const Tokens first = connect(b, "ada");
        const Tokens other = connect(b, "ada");
        UPDRAFT_COMPARE(
            tokens(b.post("/oauth/token", with(refreshing(first.refresh), "client_id", "https://other.example/c.json")))
                .error,
            std::string("invalid_grant"));
        const Tokens second = tokens(b.post("/oauth/token", refreshing(first.refresh)));
        REQUIRE((second.status == 200 && b.mcp(first.access) == 200 &&
                 b.mcp(second.access) == 200)); // a call on its way still arrives
        UPDRAFT_COMPARE(tokens(b.post("/oauth/token", refreshing(first.refresh))).error, std::string("invalid_grant"));
        REQUIRE((b.mcp(first.access) == 401 && b.mcp(second.access) == 401 &&
                 tokens(b.post("/oauth/token", refreshing(second.refresh))).error == "invalid_grant"));
        REQUIRE((b.s.happened("client-ended", "a used refresh token came again") && b.mcp(other.access) == 200));
        // signing out, by either token; what was no token is not said
        UPDRAFT_COMPARE(b.post("/oauth/revoke", { { "token", "updraft_refresh_x" } }).status, 200);
        UPDRAFT_COMPARE(b.post("/oauth/revoke", { { "token", other.refresh }, { "client_id", kClient } }).status, 200);
        UPDRAFT_COMPARE(b.mcp(other.access), 401);
        // unused for a month, and after three at the latest
        const Tokens idle = connect(b, "ada");
        b.s.clock += accounts::ClientGrant::kIdle + 1;
        UPDRAFT_COMPARE(tokens(b.post("/oauth/token", refreshing(idle.refresh))).error, std::string("invalid_grant"));
        Tokens busy = connect(b, "ada");

        for (int i = 0; i < 4; ++i)
        {
            b.s.clock += 20 * 24 * 3600;
            busy = tokens(b.post("/oauth/token", refreshing(busy.refresh)));
            UPDRAFT_COMPARE(busy.status, 200);
        }

        b.s.clock += 11 * 24 * 3600;
        UPDRAFT_COMPARE(tokens(b.post("/oauth/token", refreshing(busy.refresh))).error, std::string("invalid_grant"));
    }

    void whatEndsAnAccountEndsItsPrograms()
    {
        Bench b;
        b.start();
        b.s.add("root", Role::Admin);
        const std::string id = b.s.add("ada", Role::Admin);
        const std::string root = b.s.token("root");
        using Admin = accounts::AccountAdmin;

        const Admin::By me
        {
            "test",
            ""
        };

        const auto over = [&](const Tokens& t)
        {
            return b.mcp(t.access) == 401 &&
                   tokens(b.post("/oauth/token", refreshing(t.refresh))).error == "invalid_grant";
        };

        const std::vector<std::function<std::string(Admin&)>> changes =
        {
            [&](Admin& a)
            {
                return a.setRole(id, Role::Operator, me);
            },
            [&](Admin& a)
            {
                return a.setPassword(
                    id, base::PasswordHash::make(AccountsServer::kPassword, base::PasswordHash::cheapest()), false, me);
            }
        };

        for (const auto& change : changes)
        {
            const Tokens t = connect(b, "ada");
            REQUIRE(b.s.admin(change).empty());
            REQUIRE(over(t));
        }

        const Tokens t = connect(b, "ada");
        const auto method = [&](Admin& a)
        {
            return a.setEnabled(id, false, me);
        };

        REQUIRE(b.s.admin(method).empty());
        REQUIRE(over(t));
        const auto enableAccount = [&](Admin& a)
        {
            return a.setEnabled(id, true, me);
        };

        REQUIRE(b.s.admin(enableAccount).empty());
        // the switch for programs stops them, and they go on after it
        const Tokens u = connect(b, "ada");
        UPDRAFT_COMPARE(b.s.call("PUT", "/admin/settings", root, Json().set("access_keys", false)).status, 200);
        UPDRAFT_COMPARE(b.mcp(u.access), 401);

        Browser w
        {
            b,
            {},
            {}
        };

        w.open(query(b));
        REQUIRE(has(w.signIn("ada").body, "turned off access for programs"));
        UPDRAFT_COMPARE(b.s.call("PUT", "/admin/settings", root, Json().set("access_keys", true)).status,
                        403); // on again takes a second factor
        b.s.enrol(root);
        UPDRAFT_COMPARE(b.s.call("PUT", "/admin/settings", root, Json().set("access_keys", true)).status, 200);
        UPDRAFT_COMPARE(b.mcp(u.access), 200);
        // turning the second factor on, for whoever knew only the password; access keys go too
        const std::string session = b.s.token("ada");
        const auto keys = [&]
        {
            return b.s.call("GET", "/admin/access-keys", session).body["keys"].size();
        };

        const auto made = b.s.call("POST", "/admin/access-keys", session,
                                   Json()
                                       .set("password", AccountsServer::kPassword)
                                       .set("name", "Laptop")
                                       .set("scopes", *Json::parse(R"(["read"])"))
                                       .set("days", 7));
        REQUIRE_MESSAGE((made.status == 200 && keys() == 2 && b.mcp(made.body["key"].asString()) == 200), made.text);
        const std::string secret = b.s.enrol(session);
        REQUIRE((over(u) && b.mcp(made.body["key"].asString()) == 401 && keys() == 0));
        // and off
        b.s.clock += 30;

        Browser v
        {
            b,
            {},
            {}
        };

        v.open(query(b));
        v.signIn("ada");
        v.follow(v.post("/oauth/code", { { "code", b.s.code(secret) } }));
        const Tokens last = tokens(b.post("/oauth/token", redeeming(b, allow(v))));
        UPDRAFT_COMPARE(b.mcp(last.access), 200);
        b.s.clock += 30;
        const auto off = b.s.call("POST", "/admin/session/two-factor/remove", session,
                                  Json().set("password", AccountsServer::kPassword).set("code", b.s.code(secret)));
        REQUIRE_MESSAGE(off.status == 200, off.text);
        REQUIRE(over(last));
    }

    // A page whose name was made to lead to this computer.
    void onlyByItsOwnName()
    {
        Bench b;
        b.start();
        const auto asks = [&](const std::string& host)
        {
            io::HttpRequest r;
            r.method = "GET";
            r.url = b.issuer + "/oauth/authorize?" + query(b);

            if (!host.empty())
            {
                r.setHeader("Host", host);
            }

            return send(std::move(r));
        };

        UPDRAFT_COMPARE(asks({}).status, 200);

        const std::string port = b.issuer.substr(b.issuer.rfind(':'));
        for (const std::string& other : { "evil.example" + port, std::string("127.0.0.1"), "localhost" + port })
        {
            const Page p = asks(other);
            REQUIRE_MESSAGE((p.status == 421 && p.head.header("Set-Cookie").empty() && !has(p.body, "flow")), other);
        }
    }

    void peopleSeeAndEndThem()
    {
        Bench b;
        b.start();
        b.s.add("root", Role::Admin);
        b.s.add("vera", Role::Viewer);
        b.s.add("olga", Role::Operator);
        const Tokens t = connect(b, "vera");
        const Tokens o = connect(b, "olga", { { "may_change", "on" } });
        const std::string vera = b.s.token("vera");
        const std::string root = b.s.token("root");
        const std::string olga = b.s.token("olga");
        const auto mine = b.s.call("GET", "/admin/access-keys", vera);
        REQUIRE_MESSAGE((mine.body["keys"].size() == 1 && mine.body["sign_in_at"].asString() == b.issuer + "/mcp"),
                        mine.text);
        const Json& k = mine.body["keys"][0];
        REQUIRE((k["client"].asString() == kClient && k["name"].asString() == "Helper (client.example)" &&
                 k["back_to"].asString() == "127.0.0.1" && k["mine"].asBool() && !k["ended"].asBool()));
        const auto all = b.s.call("GET", "/admin/access-keys", root);
        UPDRAFT_COMPARE(all.body["keys"].size(), std::size_t(2));
        UPDRAFT_COMPARE(b.s.call("DELETE", "/admin/access-keys/" + k["id"].asString(), olga).status, 404);
        UPDRAFT_COMPARE(b.mcp(t.access), 200);
        UPDRAFT_COMPARE(b.s.call("DELETE", "/admin/access-keys/" + k["id"].asString(), vera).status, 200);
        UPDRAFT_COMPARE(b.mcp(t.access), 401);
        UPDRAFT_COMPARE(b.mcp(o.access), 200);

        for (const Json& one : all.body["keys"].array())
        {
            b.s.call("DELETE", "/admin/access-keys/" + one["id"].asString(), root);
        }

        UPDRAFT_COMPARE(b.mcp(o.access), 401);
        // the twenty-first takes the place of the one unused the longest
        std::vector<Tokens> many;

        for (int i = 0; i < 21; ++i)
        {
            b.s.clock += 61;
            many.push_back(connect(b, "vera"));
        }

        REQUIRE((b.mcp(many.front().access) == 401 && b.mcp(many.back().access) == 200));
        UPDRAFT_COMPARE(b.s.call("GET", "/admin/access-keys", vera).body["keys"].size(), std::size_t(20));
    }

    // Another site, another browser, and somebody with a session: none of them can say yes.
    void onlyTheBrowserThatSignedIn()
    {
        Bench b;
        b.start();
        b.s.add("ada", Role::Admin);

        Browser w
        {
            b,
            {},
            {}
        };

        w.open(query(b));
        w.signIn("ada");

        const Fields yes =
        {
            {
                "decision",
                "allow"
            }
        };

        const std::vector<std::map<std::string, std::string>> foreign =
        {
            {
                { "Origin", "https://evil.example" }
            },
            {
                { "Origin", "null" },
                { "Sec-Fetch-Site", "cross-site" }
            },
            {
                { "Sec-Fetch-Site", "same-site" }
            }
        };

        for (const auto& headers : foreign)
        {
            REQUIRE(has(w.post("/oauth/consent", yes, headers).body, "This sign-in is over"));
        }

        Browser other
        {
            b,
            {},
            w.flow
        };

        REQUIRE(has(other.post("/oauth/consent", yes).body, "This sign-in is over")); // the word without the cookie
        other.open(query(b));
        const std::string own = std::exchange(other.flow, w.flow);
        REQUIRE((own != w.flow &&
                 has(other.post("/oauth/consent", yes).body, "This sign-in is over"))); // with another browser's
        REQUIRE(has(other.get("/oauth/step?flow=" + w.flow).body, "This sign-in is over"));
        const std::string flow = std::exchange(w.flow, std::string(64, '0'));
        REQUIRE(has(w.post("/oauth/consent", yes).body, "This sign-in is over")); // the cookie without the word
        w.flow = flow;
        const std::string session = b.s.token("ada");
        REQUIRE(has(other.post("/oauth/consent", yes, { { "Authorization", "Bearer " + session } }).body,
                    "This sign-in is over"));
        other.flow = own;
        REQUIRE(has(other.follow(other.post("/oauth/consent", yes, { { "Authorization", "Bearer " + session } })).body,
                    "name=\"password\"")); // it still wants to know who that is

        // two tabs of one browser don't disturb each other
        Browser tab
        {
            b,
            w.cookies,
            {}
        };

        REQUIRE(tab.open(query(b)).head.header("Set-Cookie").empty());
        tab.signIn("ada");
        REQUIRE((!allow(tab).empty() && !allow(w).empty()));

        // too late
        Browser slow
        {
            b,
            {},
            {}
        };

        slow.open(query(b));
        slow.signIn("ada");
        b.s.clock += 601;
        REQUIRE(has(slow.post("/oauth/consent", yes).body, "This sign-in is over"));
    }

    void theSecondFactorIsAsked()
    {
        Bench b;
        b.start();
        b.s.add("ada", Role::Admin);
        const std::string secret = b.s.enrol(b.s.token("ada"));
        b.s.clock += 60;

        Browser w
        {
            b,
            {},
            {}
        };

        w.open(query(b));
        REQUIRE(has(w.signIn("ada").body, "Second factor"));
        UPDRAFT_COMPARE(b.fetched.load(), 0);
        REQUIRE(has(w.follow(w.post("/oauth/consent", { { "decision", "allow" } })).body, "Second factor"));
        REQUIRE(has(w.follow(w.post("/oauth/code", { { "code", "000000" } })).body, "role=\"alert\""));
        REQUIRE(has(w.follow(w.post("/oauth/code", { { "code", b.s.code(secret) } })).body, "Connect Helper?"));
        REQUIRE(!allow(w).empty());
        // what is still owed is settled in the console
        b.s.add("newcomer", Role::Viewer, true);

        Browser n
        {
            b,
            {},
            {}
        };

        n.open(query(b));
        REQUIRE(has(n.signIn("newcomer").body, "choose a new password"));
        REQUIRE(has(n.follow(n.post("/oauth/consent", { { "decision", "allow" } })).body, "choose a new password"));
    }

    void guessingIsAsSlowAsInTheConsole()
    {
        Bench b;
        b.start();
        b.s.add("ada", Role::Admin);

        Browser w
        {
            b,
            {},
            {}
        };

        w.open(query(b));
        std::string last;

        for (int i = 0; i < 25 && !has(last, "Too many"); ++i)
        {
            last = w.signIn("ada", "wrong " + std::to_string(i)).body;
        }

        REQUIRE_MESSAGE(has(last, "Too many"), last);
        REQUIRE(b.s.happened("sign-in-failed", "password"));
    }

    void hostileClients()
    {
        Bench b;
        b.start();
        b.s.add("ada", Role::Admin);
        const auto after = [&](const std::map<std::string, std::string>& change = {})
        {
            Browser w
            {
                b,
                {},
                {}
            };

            w.open(query(b, change));
            return w.signIn("ada").body;
        };

        // refused before anybody is asked, and the browser goes nowhere
        for (const auto& change : std::vector<std::map<std::string, std::string>>
        {
            { { "client_id", "https://127.0.0.1/c.json" } },
            { { "client_id", "http://client.example/c" } },
            { { "redirect_uri", "https://evil.example\" onclick=x" } },
            { { "redirect_uri", "javascript:alert(1)" } }
        })
        {
            Browser w
            {
                b,
                {},
                {}
            };

            const Page p = w.open(query(b, change));
            REQUIRE((p.status == 400 && w.flow.empty() && p.to().empty() && !has(p.body, "onclick")));
        }

        REQUIRE((has(after({ { "redirect_uri", "https://evil.example/back" } }), "description doesn&#39;t name") &&
                 !has(after({ { "redirect_uri", "https://evil.example/back" } }), "href=")));
        const std::string unreachable = "could not be fetched";
        b.says("moved", 302);
        REQUIRE(has(after(), unreachable));

        {
            std::lock_guard g(b.lock);

            b.document =
            {
                0,
                {},
                "no answer from 10.0.0.1"
            };
        }

        const std::string closed = after();
        REQUIRE(
            (has(closed, unreachable) && !has(closed, "10.0.0.1"))); // what is reachable from here is nobody's business

        for (const std::string& bad :
             { std::string("<html>not json"), std::string(6000, ' ') + "{}", std::string("{}") })
        {
            b.says(bad);
            REQUIRE(has(after(), "can&#39;t be connected"));
        }

        Json j = Bench::description();
        b.says(j.set("client_name", "<img src=x onerror='a'> \"&").dump());
        const std::string shown = after();
        REQUIRE_MESSAGE((has(shown, "&lt;img src=x onerror=&#39;a&#39;&gt; &quot;&amp;") && !has(shown, "<img")),
                        shown);
        // one that can't refresh gets nothing that lasts
        Json once = Json::Array{};
        j = Bench::description();
        b.says(j.set("grant_types", once.push("authorization_code")).dump());

        Browser w
        {
            b,
            {},
            {}
        };

        w.open(query(b));
        w.signIn("ada");
        const Tokens t = tokens(b.post("/oauth/token", redeeming(b, allow(w))));
        REQUIRE((t.status == 200 && t.refresh.empty() && b.mcp(t.access) == 200));
        b.s.clock += 900;
        UPDRAFT_COMPARE(b.mcp(t.access), 401);
        UPDRAFT_COMPARE(sessions(b), std::size_t(1)); // somebody left the page open above
        w.open(query(b));
        UPDRAFT_COMPARE(sessions(b), std::size_t(0));
    }

    static Page throughCompany(Bench& b, Browser& w, const std::map<std::string, std::string>& change = {})
    {
        const Page first = w.open(query(b, change));
        REQUIRE_MESSAGE(has(first.body, "Sign in with Example Corp"), first.body);
        const Page out = w.get("/oauth/company/start?flow=" + w.flow);
        REQUIRE_MESSAGE((out.status == 303 && out.to().starts_with(b.idp.issuer())), out.to());
        const Page idp = w.get(out.to());
        REQUIRE_MESSAGE(idp.to().starts_with(b.issuer + "/oauth/company?code="), idp.to());
        return w.get(idp.to());
    }

    void throughTheCompany()
    {
        Bench b(true);
        b.idp.rotate = true;
        b.start();

        Browser w
        {
            b,
            {},
            {}
        };

        const Page consent = w.follow(throughCompany(b, w));
        REQUIRE_MESSAGE((has(consent.body, "Connect Helper?") && has(consent.body, "(viewer)")), consent.body);
        Tokens t = tokens(b.post("/oauth/token", redeeming(b, allow(w))));
        REQUIRE((t.status == 200 && !t.refresh.empty() && b.mcp(t.access) == 200 && t.life <= 900));
        UPDRAFT_COMPARE(b.idp.revoked.load(), 0); // the provider's token lives on, for asking
        UPDRAFT_COMPARE(sessions(b), std::size_t(0));

        // asked at each refresh
        for (int i = 0; i < 2; ++i)
        {
            b.s.clock += 900;
            const int calls = b.idp.tokenCalls;
            t = tokens(b.post("/oauth/token", refreshing(t.refresh)));
            REQUIRE_MESSAGE((t.status == 200 && b.idp.tokenCalls == calls + 1 && b.mcp(t.access) == 200), t.error);
        }

        // it can't be asked: nothing opens, and nothing is lost
        b.s.clock += 900;

        {
            std::lock_guard g(b.idp.lock);
            b.idp.raw["/token"] = "broken";
        }

        const Tokens down = tokens(b.post("/oauth/token", refreshing(t.refresh)));
        REQUIRE((down.status == 503 && down.error == "temporarily_unavailable" && b.mcp(t.access) == 401));

        {
            std::lock_guard g(b.idp.lock);
            b.idp.raw.clear();
        }

        t = tokens(b.post("/oauth/token", refreshing(t.refresh)));
        UPDRAFT_COMPARE(t.status, 200);

        // it says no
        {
            std::lock_guard g(b.idp.lock);
            b.idp.disabled = true;
        }

        b.s.clock += 900;
        UPDRAFT_COMPARE(tokens(b.post("/oauth/token", refreshing(t.refresh))).error, std::string("invalid_grant"));

        {
            std::lock_guard g(b.idp.lock);
            b.idp.disabled = false;
        }

        UPDRAFT_COMPARE(tokens(b.post("/oauth/token", refreshing(t.refresh))).error,
                        std::string("invalid_grant")); // it ended
        REQUIRE(b.s.happened("client-ended", "the provider refused"));
    }

    void anotherRoleAtTheCompany()
    {
        Bench b(true);
        b.start();

        Browser w
        {
            b,
            {},
            {}
        };

        w.follow(throughCompany(b, w));
        const Tokens t = tokens(b.post("/oauth/token", redeeming(b, allow(w))));

        {
            std::lock_guard g(b.idp.lock);
            Json groups = Json::Array{};
            b.idp.person.set("groups", groups.push("it"));
        }

        b.s.clock += 900;
        UPDRAFT_COMPARE(tokens(b.post("/oauth/token", refreshing(t.refresh))).error, std::string("invalid_grant"));

        // without a refresh token the provider can't be asked, so there is nothing that lasts
        {
            std::lock_guard g(b.idp.lock);
            b.idp.giveRefresh = false;
        }

        Browser v
        {
            b,
            {},
            {}
        };

        v.follow(throughCompany(b, v));
        const Tokens once = tokens(b.post("/oauth/token", redeeming(b, allow(v))));
        REQUIRE((once.status == 200 && once.refresh.empty() && b.mcp(once.access) == 200));
        b.s.clock += 900;
        UPDRAFT_COMPARE(b.mcp(once.access), 401);
    }

    void theCompanysAnswerIsForOneBrowser()
    {
        Bench b(true);
        b.start();

        Browser w
        {
            b,
            {},
            {}
        };

        Browser victim
        {
            b,
            {},
            {}
        };

        w.open(query(b));
        victim.open(query(b));
        const Page idp = w.get(w.get("/oauth/company/start?flow=" + w.flow).to());
        REQUIRE(has(victim.get(idp.to()).body, "This sign-in is over")); // signing somebody else in as me
        REQUIRE(has(victim.get("/oauth/company/start?flow=" + w.flow).body, "This sign-in is over"));
        REQUIRE(has(w.get("/oauth/company?code=x&state=y").body, "This sign-in is over"));
        const std::string state = param(idp.to(), "state");
        REQUIRE(has(w.follow(w.get("/oauth/company?error=access_denied&error_description=%3Cb%3Ehello&state=" +
                                   Url::percentEncode(state)))
                        .body,
                    "did not sign you in"));
        REQUIRE(has(w.get(idp.to()).body, "This sign-in is over")); // a state works once
        // the console's own way can't be sent to that page
        const auto start = b.s.call("POST", "/admin/session/sso/start", {},
                                    Json()
                                        .set("challenge", "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM")
                                        .set("redirect_uri", b.issuer + "/oauth/company"));
        UPDRAFT_COMPARE(start.status, 400);

        // a password of an account that belongs to the company does not get around asking it
        Browser c
        {
            b,
            {},
            {}
        };

        c.follow(throughCompany(b, c));
        const auto changePassword = [&]
        {
            auto& store = b.s.server().accounts().store();
            auto a = store.all().front();
            a.password = base::PasswordHash::make(AccountsServer::kPassword, base::PasswordHash::cheapest());
            REQUIRE(store.save(a));
        };

        b.s.server().exclusively(changePassword);

        Browser p
        {
            b,
            {},
            {}
        };

        p.open(query(b));
        REQUIRE(has(p.signIn("pat@example.com").body, "signs in through the company"));
    }

    // Two renewals at the same moment, while the provider thinks: never two lines of tokens. What ends meanwhile stays
    // ended.
    void renewingAtTheSameMoment()
    {
        Bench b(true);
        b.idp.rotate = true;
        b.start();

        Browser w
        {
            b,
            {},
            {}
        };

        w.follow(throughCompany(b, w));
        Tokens t = tokens(b.post("/oauth/token", redeeming(b, allow(w))));
        b.s.clock += 900;
        b.idp.delayMs = 600;
        Tokens one;
        Tokens two;
        const auto work = [&]
        {
            one = tokens(b.post("/oauth/token", refreshing(t.refresh)));
        };

        const auto refreshAgain = [&]
        {
            two = tokens(b.post("/oauth/token", refreshing(t.refresh)));
        };

        std::thread first(work);
        std::thread second(refreshAgain);
        first.join();
        second.join();
        REQUIRE_MESSAGE(((one.status == 200) + (two.status == 200) == 1), (one.error + " " + two.error));
        t = one.status == 200 ? one : two;
        UPDRAFT_COMPARE(b.mcp(t.access), 200);
        // the account is disabled while the provider is asked
        b.s.clock += 900;
        const auto listener = [&]
        {
            one = tokens(b.post("/oauth/token", refreshing(t.refresh)));
        };

        std::thread late(listener);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const auto disableAccount = [&]
        {
            auto& store = b.s.server().accounts().store();
            auto a = store.all().front();
            a.enabled = false;
            REQUIRE(store.save(a));
        };

        b.s.server().exclusively(disableAccount);
        late.join();
        REQUIRE((one.status == 400 && one.error == "invalid_grant" && one.access.empty() && one.refresh.empty()));
    }

    // As it runs in earnest: the address is https, and a proxy in front of the server speaks it.
    void behindHttps()
    {
        AccountsServer s;
        s.options().mcp = true;
        s.options().mcpSignIn = "https://fleet.example.com";
        s.options().clientFetch = [](io::HttpRequest)
        {
            return accounts::BoundedFetch::Reply
            {
                200,
                Bench::description().dump(),
                {}
            };
        };

        s.start();
        const std::string base = s.base();
        const std::string https = "https://fleet.example.com";
        const auto go =
            [&](const std::string& method, const std::string& path, const std::string& body, const std::string& cookie)
        {
            io::HttpRequest r;
            r.method = method;
            r.url = base + path;
            r.body = body;

            if (!body.empty())
            {
                r.setHeader("Content-Type", "application/x-www-form-urlencoded");
            }

            if (!cookie.empty())
            {
                r.setHeader("Cookie", cookie);
            }

            r.setHeader("Origin", method == "POST" ? https : "");
            return send(std::move(r));
        };

        s.add("ada", Role::Admin);
        const Page first =
            go("GET",
               "/oauth/authorize?" + form(
               {
                   { "response_type", "code" },
                   { "client_id", kClient },
                   { "redirect_uri", kBack },
                   { "resource", https + "/mcp" },
                   { "code_challenge", "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM" },
                   { "code_challenge_method", "S256" }
               }),
               {}, {});
        const std::string set = first.head.header("Set-Cookie");
        const std::string cookie = set.substr(0, set.find(';'));
        const std::string flow = between(first.body, "name=\"flow\" value=\"", "\"");
        const auto strict = [](const std::string& c)
        {
            return has(c, "; Secure") && has(c, "; Path=/;") && has(c, "HttpOnly") && !has(c, "Domain");
        };

        REQUIRE_MESSAGE((set.starts_with("__Host-updraft-sign-in=") && strict(set)), set);
        const Page in =
            go("POST", "/oauth/sign-in",
               form({ { "flow", flow }, { "user", "ada" }, { "password", AccountsServer::kPassword } }), cookie);
        const std::string device = in.head.header("Set-Cookie");
        REQUIRE_MESSAGE((in.status == 303 && device.starts_with("__Host-updraft-device=") && strict(device)),
                        (device + in.body));

        std::string html;
        for (int i = 0; i < 200 && !has(html, "Connect Helper?"); ++i)
        {
            html = go("GET", in.to(), {}, cookie).body;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }

        const Page done = go("POST", "/oauth/consent", form({ { "flow", flow }, { "decision", "allow" } }), cookie);
        UPDRAFT_COMPARE(param(done.to(), "iss"), https);
        UPDRAFT_COMPARE(s.call("GET", "/.well-known/oauth-authorization-server", {}).body["token_endpoint"].asString(),
                        https + "/oauth/token");
        UPDRAFT_COMPARE(s.call("GET", "/.well-known/oauth-protected-resource/mcp", {}).body["resource"].asString(),
                        https + "/mcp");
        const Page got = go("POST", "/oauth/token",
                            form(
                            {
                                { "grant_type", "authorization_code" },
                                { "code", param(done.to(), "code") },
                                { "redirect_uri", kBack },
                                { "client_id", kClient },
                                { "code_verifier", verifier() },
                                { "resource", https + "/mcp" }
                            }),
                            {});
        UPDRAFT_COMPARE(got.status, 403); // programs send no Origin
    }

    // Tokens are in the database as hashes, and the server goes on with them after a restart.
    void aRestart()
    {
        const std::string file = "/tmp/updraft-oauth-" + base::Crypto::toHex(base::Crypto::randomBytes(6)) + ".sqlite";

        {
            Bench b(false, file);
            b.start();
            b.s.add("ada", Role::Admin);
            const Tokens t = connect(b, "ada");
            b.s.stop();
            b.s.start();
            UPDRAFT_COMPARE(b.mcp(t.access), 200);
            UPDRAFT_COMPARE(tokens(b.post("/oauth/token", refreshing(t.refresh))).status, 200);

            std::string why;
            const auto d = db::Database::open("sqlite://" + file, &why);
            for (const char* table : { "auth_grants", "auth_grant_tokens" })
            {
                const auto rows = d->query(std::string("SELECT * FROM ") + table);
                REQUIRE((rows && !rows->empty()));

                for (const auto& r : *rows)
                {
                    for (std::size_t i = 0; i < r.size(); ++i)
                    {
                        REQUIRE((!has(r.text(i), t.access.substr(15)) && !has(r.text(i), t.refresh.substr(16, 64))));
                    }
                }
            }
        }

        for (const char* part : { "", "-wal", "-shm" })
        {
            std::remove((file + part).c_str());
        }
    }

    // A step may still be at work when the server stops.
    void stoppingMeanwhile()
    {
        for (int i = 0; i < 5; ++i)
        {
            Bench b(true);
            b.start();
            b.s.add("ada", Role::Admin);

            Browser w
            {
                b,
                {},
                {}
            };

            w.open(query(b));
            const auto work = [&]
            {
                w.post("/oauth/sign-in", { { "user", "ada" }, { "password", AccountsServer::kPassword } });
            };

            std::thread t(work);
            std::this_thread::sleep_for(std::chrono::milliseconds(i * 3));
            b.s.stop();
            t.join();
        }
    }
};

UPDRAFT_CASE(TstMcpOauth, whatClientsReadFirst)
UPDRAFT_CASE(TstMcpOauth, offUnlessAskedFor)
UPDRAFT_CASE(TstMcpOauth, theWholeWay)
UPDRAFT_CASE(TstMcpOauth, whatTheProgramIsTold)
UPDRAFT_CASE(TstMcpOauth, signingTakesASecondFactor)
UPDRAFT_CASE(TstMcpOauth, runIsNeverGranted)
UPDRAFT_CASE(TstMcpOauth, codesWorkOnceForWhoAsked)
UPDRAFT_CASE(TstMcpOauth, aCopiedRefreshTokenEndsAll)
UPDRAFT_CASE(TstMcpOauth, whatEndsAnAccountEndsItsPrograms)
UPDRAFT_CASE(TstMcpOauth, onlyByItsOwnName)
UPDRAFT_CASE(TstMcpOauth, peopleSeeAndEndThem)
UPDRAFT_CASE(TstMcpOauth, onlyTheBrowserThatSignedIn)
UPDRAFT_CASE(TstMcpOauth, theSecondFactorIsAsked)
UPDRAFT_CASE(TstMcpOauth, guessingIsAsSlowAsInTheConsole)
UPDRAFT_CASE(TstMcpOauth, hostileClients)
UPDRAFT_CASE(TstMcpOauth, throughTheCompany)
UPDRAFT_CASE(TstMcpOauth, anotherRoleAtTheCompany)
UPDRAFT_CASE(TstMcpOauth, theCompanysAnswerIsForOneBrowser)
UPDRAFT_CASE(TstMcpOauth, renewingAtTheSameMoment)
UPDRAFT_CASE(TstMcpOauth, behindHttps)
UPDRAFT_CASE(TstMcpOauth, aRestart)
UPDRAFT_CASE(TstMcpOauth, stoppingMeanwhile)
