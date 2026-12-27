#include "OAuthDoor.h"

#include "McpDoor.h"
#include "OAuthPages.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Origin.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Text.h"
#include "updraft/base/TextCodec.h"
#include "updraft/base/Url.h"

using namespace updraft::accounts;
using updraft::base::FormFields;
using updraft::base::Json;
using updraft::base::Text;
using updraft::base::Url;
using updraft::http::Headers;
using updraft::http::HttpServer;
using updraft::http::Responder;

namespace
{

constexpr std::int64_t kFlowLife = 600, kDeviceLife = 365 * 24 * 3600;
constexpr std::size_t kMaxForm = 16 * 1024;
const RateLimiter::Rule kPages{ 60, std::chrono::seconds(1) }, kTokens{ 120, std::chrono::seconds(1) };
constexpr const char *kBrowser = "updraft-sign-in", *kDevice = "updraft-device";
const std::string kResource = "/.well-known/oauth-protected-resource",
                  kServer = "/.well-known/oauth-authorization-server";

// Hands on what a handler answers, whenever that is.
struct Later final : Responder::Connection
{
    explicit Later(std::function<void(int, const Json&)> then)
        : m_then(std::move(then))
    {}

    void write(std::string bytes) override
    {
        const auto head = bytes.find("\r\n\r\n");
        std::int64_t status = 500;

        if (bytes.size() > 12)
        {
            Text::toInt64(bytes.substr(9, 3), &status);
        }

        m_then(int(status), head == std::string::npos
                                ? Json()
                                : HttpServer::parseObject(std::string_view(bytes).substr(head + 4)).value_or(Json()));
    }

    void abort() override {}

    bool open() const override { return true; }

private:
    std::function<void(int, const Json&)> m_then;
};

Json words(std::initializer_list<const char*> all)
{
    Json out = Json::Array{};

    for (const char* w : all)
    {
        out.push(w);
    }

    return out;
}

} // namespace

std::string OAuthDoor::problem(const std::string& address, bool mcp, const std::optional<SsoConfig>& sso)
{
    if (address.empty())
    {
        return {};
    }

    if (!mcp)
    {
        return "--mcp-sign-in needs --mcp";
    }

    if (OAuthAddress::issuer(address).empty())
    {
        return "--mcp-sign-in wants this server's public address, such as https://fleet.example.com:8444, without a path";
    }

    const bool same = !sso || updraft::base::Origin::of(sso->publicUrl) == updraft::base::Origin::of(address);
    return same ? std::string() : "--mcp-sign-in and public_url of sso have to be the same address";
}

OAuthDoor::OAuthDoor(AccountsApi& accounts, const std::string& address, Around around, RateLimiter::Clock clock)
    : m_accounts(accounts),
      m_issuer(OAuthAddress::issuer(address)),
      m_around(std::move(around)),
      m_limits(std::move(clock)),
      m_queue(std::make_unique<WorkQueue>(WorkQueue::Limits
      {
          .threads = 2,
          .queued = 16,
          .perKey = 2,
          .perSite = 8
      }))
{
    if (!m_around.fetch)
    {
        m_around.fetch = [q = m_queue.get()](updraft::io::HttpRequest r)
        {
            return BoundedFetch::run(std::move(r), { std::chrono::milliseconds(5000), ClientMetadata::kMaxBytes },
                                     &q->stopping());
        };
    }
}

// Taken away under the lock, as somebody may be signing in; ended outside it, because its workers need the lock for their last step.
void OAuthDoor::stop()
{
    std::unique_ptr<WorkQueue> last;
    m_around.exclusive(
        [&]
        {
            last = std::move(m_queue);
        });
}

std::string OAuthDoor::challenge(bool badToken) const
{
    return "Bearer resource_metadata=\"" + m_issuer + kResource + McpDoor::kPath + "\", scope=\"read\"" +
           (badToken ? ", error=\"invalid_token\"" : "");
}

const std::map<std::string, OAuthDoor::Handler>& OAuthDoor::handlers()
{
    using D = OAuthDoor;

    static const std::map<std::string, Handler> h =
    {
        {
            "GET " + kResource,
            &D::resourceMetadata
        },
        {
            "GET " + kResource + McpDoor::kPath,
            &D::resourceMetadata
        },
        {
            "GET " + kServer,
            &D::serverMetadata
        },
        {
            "GET /oauth/authorize",
            &D::authorize
        },
        {
            "GET /oauth/step",
            &D::step
        },
        {
            "POST /oauth/sign-in",
            &D::signIn
        },
        {
            "POST /oauth/code",
            &D::code
        },
        {
            "GET /oauth/company/start",
            &D::companyStart
        },
        {
            "GET /oauth/company",
            &D::company
        },
        {
            "POST /oauth/consent",
            &D::consent
        },
        {
            "POST /oauth/token",
            &D::token
        },
        {
            "POST /oauth/revoke",
            &D::revoke
        }
    };

    return h;
}

bool OAuthDoor::serve(const ResponderPtr& s, const Request& r)
{
    const bool mine = r.path.starts_with("/oauth/") || r.path == kServer || r.path == kResource ||
                      r.path == kResource + McpDoor::kPath;
    if (!mine)
    {
        return false;
    }

    const auto refuse = [&s](int status, const char* why, Headers more = {})
    {
        json(s, status, Json().set("message", why).set("ok", false), std::move(more));
        return true;
    };

    if (!m_accounts.safeChannel(r))
    {
        return refuse(403, "This works over https only.");
    }

    if (!calledRightly(r))
    {
        return refuse(421, "This is not the address of this server.");
    }

    const auto h = handlers().find(r.method + " " + r.path);

    if (h == handlers().end())
    {
        const std::string other = r.method == "POST" ? "GET" : "POST";
        return handlers().contains(other + " " + r.path) ? refuse(405, "method not allowed", { { "Allow", other } })
                                                         : refuse(404, "not found");
    }

    const bool program = r.path == "/oauth/token" || r.path == "/oauth/revoke";
    if (!m_limits.take((program ? "token " : "page ") + r.client.network, program ? kTokens : kPages))
    {
        return refuse(429, "Too many requests. Wait a moment.", { { "Retry-After", "5" } });
    }

    (this->*h->second)(s, r);
    return true;
}

// ---- answers ----

void OAuthDoor::json(const ResponderPtr& s, int status, const Json& body, Headers more)
{
    more.insert(more.end(), { { "Cache-Control", "no-store" }, { "X-Content-Type-Options", "nosniff" } });
    s->sendJson(status, body, std::move(more));
}

void OAuthDoor::page(const ResponderPtr& s, int status, const std::string& html, const Headers& more)
{
    Headers h =
    {
        {
            "Content-Type",
            "text/html; charset=utf-8"
        },
        {
            "Content-Security-Policy",
            OAuthPages::policy()
        },
        {
            "X-Frame-Options",
            "DENY"
        },
        {
            "X-Content-Type-Options",
            "nosniff"
        },
        {
            "Referrer-Policy",
            "no-referrer"
        },
        {
            "Cross-Origin-Opener-Policy",
            "same-origin"
        },
        {
            "Cache-Control",
            "no-store"
        }
    };

    h.insert(h.end(), more.begin(), more.end());
    s->send(status, html, h);
}

void OAuthDoor::onward(const ResponderPtr& s, const std::string& flow, Headers more) const
{
    more.insert(more.end(),
    {
        { "Location", "/oauth/step?flow=" + flow },
        { "Referrer-Policy", "no-referrer" },
        { "Cache-Control", "no-store" }
    });
    s->send(303, "", more);
}

void OAuthDoor::lost(const ResponderPtr& s) const
{
    page(s, 400,
         OAuthPages::over("This sign-in is over",
                          "It ran out, was finished, or belongs to another browser. Start again in the program.", {},
                          {}));
}

std::string OAuthDoor::cookie(const Request& r, const char* name) const
{
    const std::string wanted = (m_issuer.starts_with("https:") ? "__Host-" : "") + std::string(name) + "=";
    for (const std::string& one : Text::split(r.header("cookie"), ';'))
    {
        const std::string c = Text::trimmedUnicode(one);
        if (c.starts_with(wanted))
        {
            return c.substr(wanted.size());
        }
    }

    return {};
}

std::string OAuthDoor::setCookie(const char* name, const std::string& value, std::int64_t life) const
{
    const bool https = m_issuer.starts_with("https:");
    return (https ? "__Host-" : "") + std::string(name) + "=" + value + "; Path=/; HttpOnly; SameSite=Lax" +
           (https ? "; Secure" : "") + (life ? "; Max-Age=" + std::to_string(life) : std::string());
}

// ---- what clients read first ----

void OAuthDoor::resourceMetadata(const ResponderPtr& s, const Request&)
{
    Json servers = Json::Array{};
    servers.push(m_issuer);
    json(s, 200,
         Json()
             .set("resource", m_issuer + McpDoor::kPath)
             .set("authorization_servers", std::move(servers))
             .set("scopes_supported", words({ "read" }))
             .set("bearer_methods_supported", words({ "header" }))
             .set("resource_name", "Updraft Fleet"));
}

void OAuthDoor::serverMetadata(const ResponderPtr& s, const Request&)
{
    Json scopes = Json::Array{};

    for (const KeyScope k : ClientGrant::offered())
    {
        scopes.push(KeyScopes::name(k));
    }

    json(s, 200,
         Json()
             .set("issuer", m_issuer)
             .set("authorization_endpoint", m_issuer + "/oauth/authorize")
             .set("token_endpoint", m_issuer + "/oauth/token")
             .set("revocation_endpoint", m_issuer + "/oauth/revoke")
             .set("response_types_supported", words({ "code" }))
             .set("response_modes_supported", words({ "query" }))
             .set("grant_types_supported", words({ "authorization_code", "refresh_token" }))
             .set("code_challenge_methods_supported", words({ "S256" }))
             .set("token_endpoint_auth_methods_supported", words({ "none" }))
             .set("revocation_endpoint_auth_methods_supported", words({ "none" }))
             .set("scopes_supported", std::move(scopes))
             .set("authorization_response_iss_parameter_supported", true)
             .set("client_id_metadata_document_supported", true));
}

// ---- the person's side ----

void OAuthDoor::drop(const std::vector<Flow>& gone)
{
    for (const Flow& f : gone)
    {
        if (!f.token.empty())
        {
            m_accounts.closeSession(f.token, f.network);
        }
    }
}

void OAuthDoor::authorize(const ResponderPtr& s, const Request& r)
{
    Flow f
    {
        .network = r.client.network,
        .site = r.client.site.empty() ? r.client.network : r.client.site,
        .until = m_around.now() + kFlowLife,
        .id = AccountStore::newToken()
    };

    f.ask = AuthorizeRequest::parse(r.query.raw(), m_issuer);

    if (!f.ask.unusable.empty())
    {
        return page(s, 400,
                    OAuthPages::over("This program can't be connected",
                                     "Something is wrong with what it asked for: " + f.ask.unusable + ".", {}, {}));
    }

    std::string browser = cookie(r, kBrowser);
    Headers more;

    if (browser.size() != 64)
    {
        browser = AccountStore::newToken();
        more.emplace_back("Set-Cookie", setCookie(kBrowser, browser, 0));
    }

    f.browser = AccountStore::hashOf(browser);
    show(s, f, more);
    const std::string key = AccountStore::hashOf(f.id);
    drop(m_flows.keep(key, std::move(f), m_around.now()));
}

std::string OAuthDoor::clientHost(const Flow& f)
{
    const auto u = Url::parse(f.ask.client);
    return u ? u->host() : std::string();
}

void OAuthDoor::show(const ResponderPtr& s, const Flow& f, const Headers& more)
{
    if (f.busy)
    {
        return page(s, 200, OAuthPages::wait(f.id), more);
    }

    if (f.stage == Stage::SignIn)
    {
        const SsoConfig* c = m_accounts.company();
        return page(s, 200,
                    OAuthPages::signIn(
                        { f.id, clientHost(f), c ? c->name : std::string(), f.problem, !m_accounts.companyOnly() }),
                    more);
    }

    if (f.stage == Stage::Code)
    {
        return page(s, 200, OAuthPages::code(f.id, f.problem), more);
    }

    if (f.stage == Stage::Over)
    {
        return page(s, 200, OAuthPages::over(f.heading, f.problem, f.back, f.client ? f.client->name : std::string()),
                    more);
    }

    const Caller who = m_accounts.personFor(f.token);

    if (who.kind != Caller::Kind::Person)
    {
        return lost(s); // the session ended meanwhile
    }

    OAuthPages::Consent p
    {
        f.id,
        f.client->name,
        f.client->host,
        Url::parse(f.ask.redirect)->host(),
        who.account.name,
        Roles::name(who.role()),
        ClientMetadata::isLocal(f.ask.redirect),
        {},
        f.ask.scopes
    };

    for (const KeyScope k : ClientGrant::offered())
    {
        if (Roles::covers(who.role(), KeyScopes::least(k)) && (k != KeyScope::Sign || m_accounts.mayApprove(who).may))
        {
            p.offered.push_back(k);
        }
    }

    page(s, 200, OAuthPages::consent(p), more);
}

OAuthDoor::Flow* OAuthDoor::flowOf(const Fields& f, const Request& r)
{
    drop(m_flows.dropOver(m_around.now()));
    Flow* flow = m_flows.find(AccountStore::hashOf(f.value("flow")), m_around.now());
    return flow && updraft::base::Secret::equal(flow->browser, AccountStore::hashOf(cookie(r, kBrowser))) ? flow
                                                                                                          : nullptr;
}

void OAuthDoor::step(const ResponderPtr& s, const Request& r)
{
    const auto q = FormFields::parse(r.query.raw(), nullptr);
    const Flow* f = q ? flowOf(*q, r) : nullptr;
    f ? show(s, *f) : lost(s);
}

// On this computer a web page can give its own name this server's address and then counts as the same site: only the name in the request tells. Behind
// https the browser checks the name, and a proxy may send another one.
bool OAuthDoor::calledRightly(const Request& r) const
{
    return m_issuer.starts_with("https:") || "http://" + Text::lower(r.header("host")) == m_issuer;
}

// Our pages ask for no referrer, so a browser may call their origin "null". Another site can say that too, but it has neither the cookie nor the word.
bool OAuthDoor::fromHere(const Request& r) const
{
    const std::string origin = r.header("origin"), site = r.header("sec-fetch-site");
    return (origin.empty() || origin == "null" || origin == m_issuer) && (site.empty() || site == "same-origin");
}

OAuthDoor::Flow* OAuthDoor::posted(const ResponderPtr& s, const Request& r, Stage at, std::optional<Fields>* fields)
{
    if (!fromHere(r))
    {
        m_around.refused(r, "a form of another site");
        lost(s);
        return nullptr;
    }

    if (r.body.size() <= kMaxForm && r.header("content-type").starts_with("application/x-www-form-urlencoded"))
    {
        *fields = FormFields::parse(r.body, nullptr);
    }

    Flow* f = *fields ? flowOf(**fields, r) : nullptr;

    if (!f)
    {
        return lost(s), nullptr;
    }

    if (f->busy || f->stage != at)
    {
        return onward(s, f->id), nullptr; // sent twice, or an old page
    }

    f->problem.clear();
    return f;
}

void OAuthDoor::ask(const Request& outer, const std::string& path, const Json& body,
                    std::function<void(int, const Json&)> then)
{
    Request inner;
    inner.method = "POST";
    inner.path = path;
    inner.body = body.dump();
    inner.peer = outer.peer;
    inner.client = outer.client;
    inner.openBefore = outer.openBefore;
    m_around.handle(std::make_shared<Responder>(std::make_shared<Later>(std::move(then))), inner);
}

void OAuthDoor::signIn(const ResponderPtr& s, const Request& r)
{
    std::optional<Fields> in;
    Flow* f = posted(s, r, Stage::SignIn, &in);

    if (!f)
    {
        return;
    }

    f->busy = true;
    Json body;
    body.set("user", in->value("user")).set("password", in->value("password")).set("client", "Sign-in page");

    if (const std::string device = cookie(r, kDevice); !device.empty())
    {
        body.set("device", device);
    }

    ask(r, "/admin/session", body,
        [this, id = f->id, s, r](int status, const Json& a)
        {
            answered(id, s, r, status, a);
        });
}

void OAuthDoor::code(const ResponderPtr& s, const Request& r)
{
    std::optional<Fields> in;
    Flow* f = posted(s, r, Stage::Code, &in);

    if (!f)
    {
        return;
    }

    f->busy = true;
    ask(r, "/admin/session/code", Json().set("challenge", f->challenge).set("code", in->value("code")),
        [this, id = f->id, s, r](int status, const Json& a)
        {
            answered(id, s, r, status, a);
        });
}

// What the console's own sign-in said.
void OAuthDoor::answered(const std::string& flow, const ResponderPtr& s, const Request& r, int status, const Json& a)
{
    const std::string token = a["token"].asString();
    Flow* f = m_flows.find(AccountStore::hashOf(flow), m_around.now());

    if (!f)
    {
        if (!token.empty())
        {
            m_accounts.closeSession(token, r.client.network);
        }

        return lost(s);
    }

    f->busy = false;

    if (status != 200)
    {
        f->problem = a["message"].asString().empty() ? "That did not work. Try again." : a["message"].asString();

        if (a["restart"].asBool())
        {
            f->stage = Stage::SignIn;
        }

        return onward(s, flow);
    }

    if (a["code_required"].asBool())
    {
        f->challenge = a["challenge"].asString();
        f->stage = Stage::Code;
        return onward(s, flow);
    }

    f->token = token;
    f->challenge.clear();
    f->busy = true; // until its program is known
    f->device = a["device"].asString();

    if (!a["owes"].asString().empty())
    {
        finish(*f, "Something to settle first",
               a["owes"].asString() == "password" ? "Sign in with the console first and choose a new password."
                                                  : "Sign in with the console first and set up a second factor.");
    }
    else if (const std::string why = m_accounts.connectProblem(token); !why.empty())
    {
        finish(*f, "This can't be connected", why);
    }
    else
    {
        return describe(*f, s, r);
    }

    onward(s, flow, keepDevice(*f));
}

Headers OAuthDoor::keepDevice(Flow& f) const
{
    const std::string device = std::exchange(f.device, {});
    return device.empty() ? Headers{} : Headers{ { "Set-Cookie", setCookie(kDevice, device, kDeviceLife) } };
}

void OAuthDoor::finish(Flow& f, const std::string& heading, const std::string& why, const std::string& back)
{
    if (!f.token.empty())
    {
        m_accounts.closeSession(std::exchange(f.token, {}), f.network);
    }

    f.stage = Stage::Over;
    f.busy = false;
    f.heading = heading;
    f.problem = why;
    f.back = back;
}

// Who the program is, from its own document. Only now: a stranger can't make this server fetch anything.
void OAuthDoor::describe(Flow& f, const ResponderPtr& s, const Request& r)
{
    updraft::io::HttpRequest q;
    q.method = "GET";
    q.url = f.ask.client;
    q.publicOnly = true;
    q.setHeader("Accept", "application/json");
    const std::string id = f.id;

    const bool taken = m_queue && m_queue->post({ r.client.network, f.site },
                                                [this, id, s, q]
                                                {
                                                    const auto reply = m_around.fetch(q);
                                                    m_around.exclusive(
                                                        [&]
                                                        {
                                                            described(id, s, reply);
                                                        });
                                                });
    if (taken)
    {
        return;
    }

    finish(f, "The server is busy", "Start again in the program in a moment.");
    onward(s, id, keepDevice(f));
}

void OAuthDoor::described(const std::string& flow, const ResponderPtr& s, const BoundedFetch::Reply& reply)
{
    Flow* f = m_flows.find(AccountStore::hashOf(flow), m_around.now());

    if (!f)
    {
        return lost(s);
    }

    static const std::string heading = "This program can't be connected";
    std::string why = "its description could not be fetched from " +
                      clientHost(*f); // no more than that: what is reachable from here is nobody's business
    f->client = reply.status == 200 ? ClientMetadata::parse(reply.body, f->ask.client, &why) : std::nullopt;

    if (!f->client)
    {
        finish(*f, heading, "The server refused it: " + why + ".");
    }
    else if (!f->client->goesBackTo(f->ask.redirect))
    {
        finish(*f, heading, "The server refused it: it wants the answer at an address its description doesn't name.");
    }
    else if (!f->ask.error.empty())
    {
        finish(*f, heading, f->ask.why,
               backTo(*f, "error=" + f->ask.error + "&error_description=" + Url::percentEncode(f->ask.why)));
    }
    else
    {
        f->stage = Stage::Consent;
    }

    f->busy = false;
    onward(s, flow, keepDevice(*f));
}

std::string OAuthDoor::backTo(const Flow& f, const std::string& answer) const
{
    const std::string state = f.ask.state.empty() ? std::string() : "&state=" + Url::percentEncode(f.ask.state);
    return f.ask.redirect + (f.ask.redirect.find('?') == std::string::npos ? "?" : "&") + answer + state +
           "&iss=" + Url::percentEncode(m_issuer);
}

void OAuthDoor::consent(const ResponderPtr& s, const Request& r)
{
    std::optional<Fields> in;
    Flow* f = posted(s, r, Stage::Consent, &in);

    if (!f)
    {
        return;
    }

    ClientGrants::Asked asked
    {
        f->client->id,
        f->client->name + " (" + f->client->host + ")",
        Url::parse(f->ask.redirect)->host(),
        f->ask.redirect,
        f->ask.challenge,
        { KeyScope::Read },
        f->client->refreshes
    };

    for (const KeyScope k : KeyScopes::all())
    {
        if (in->has(std::string("may_") + KeyScopes::name(k)))
        {
            asked.scopes.insert(k);
        }
    }

    std::string answer = "error=access_denied";

    if (in->value("decision") == "allow")
    {
        const auto a = m_accounts.connect(f->token, asked, r.client.address);

        if (a.code.empty())
        {
            finish(*f, "This can't be connected", a.problem);
            return onward(s, f->id);
        }

        f->token.clear(); // it is over
        answer = "code=" + a.code;
    }
    else if (in->value("decision") != "deny")
    {
        return onward(s, f->id);
    }

    const std::string html = OAuthPages::back(backTo(*f, answer), f->client->name), key = AccountStore::hashOf(f->id);
    finish(*f, {}, {});
    m_flows.erase(key);
    page(s, 200, html);
}

// ---- through the company ----

void OAuthDoor::companyStart(const ResponderPtr& s, const Request& r)
{
    const auto q = FormFields::parse(r.query.raw(), nullptr);
    Flow* f = q ? flowOf(*q, r) : nullptr;

    if (!f || !m_accounts.company())
    {
        return lost(s);
    }

    if (f->busy || f->stage != Stage::SignIn)
    {
        return onward(s, f->id);
    }

    f->busy = true;
    f->problem.clear();
    f->verifier = AccountStore::newToken() + "." + updraft::base::Origin::digest(m_accounts.company()->publicUrl);
    m_accounts.startCompany(r, updraft::base::Base64Url::encode(updraft::base::Crypto::sha256(f->verifier)),
                            [this, id = f->id, s](const SsoSignIn::Started& st)
                            {
                                Flow* f = m_flows.find(AccountStore::hashOf(id), m_around.now());

                                if (!f)
                                {
                                    return lost(s);
                                }

                                f->busy = false;
                                f->companyState = st.state;

                                if (st.outcome == SignInMethod::Outcome::Ok)
                                {
                                    return s->send(303, "",
                                                   {
                                                       { "Location", st.url },
                                                       { "Referrer-Policy", "no-referrer" },
                                                       { "Cache-Control", "no-store" }
                                                   });
                                }

                                f->problem = st.message;
                                onward(s, id);
                            });
}

void OAuthDoor::company(const ResponderPtr& s, const Request& r)
{
    const auto q = FormFields::parse(r.query.raw(), nullptr);
    const std::string state = q ? q->value("state") : std::string();
    const std::string key = state.empty() ? state
                                          : m_flows.keyOf(
                                                [&](const Flow& f)
                                                {
                                                    return !f.companyState.empty() && f.companyState == state;
                                                });
    Flow* f = key.empty() ? nullptr : m_flows.find(key, m_around.now());

    if (!f || !updraft::base::Secret::equal(f->browser, AccountStore::hashOf(cookie(r, kBrowser))))
    {
        return lost(s);
    }

    if (f->busy || f->stage != Stage::SignIn)
    {
        return onward(s, f->id);
    }

    f->companyState.clear(); // once

    if (q->value("code").empty())
    {
        f->problem = m_accounts.company()->name + " did not sign you in.";
        return onward(s, f->id);
    }

    f->busy = true;
    ask(r, "/admin/session/sso/finish",
        Json()
            .set("state", state)
            .set("code", q->value("code"))
            .set("verifier", std::exchange(f->verifier, {}))
            .set("client", "Sign-in page"),
        [this, id = f->id, s, r](int status, const Json& a)
        {
            answered(id, s, r, status, a);
        });
}

// ---- the program's side ----

std::optional<OAuthDoor::Fields> OAuthDoor::form(const ResponderPtr& s, const Request& r)
{
    const auto refuse = [&s](int status, const char* error, const std::string& why)
    {
        json(s, status, Json().set("error", error).set("error_description", why));
        return std::nullopt;
    };

    if (!r.header("origin").empty())
    {
        return refuse(403, "invalid_request", "Not from a web page.");
    }

    if (!r.header("authorization").empty())
    {
        return refuse(401, "invalid_client", "Programs have no secret here.");
    }

    if (r.body.size() > kMaxForm || !r.header("content-type").starts_with("application/x-www-form-urlencoded"))
    {
        return refuse(400, "invalid_request", "A form is expected.");
    }

    std::string why;
    auto f = FormFields::parse(r.body, &why);
    return f ? f : refuse(400, "invalid_request", why);
}

void OAuthDoor::token(const ResponderPtr& s, const Request& r)
{
    const auto f = form(s, r);
    if (f)
    {
        m_accounts.clients().token(*f, { r.client.address, r.client.network }, m_issuer,
                                   [s](const ClientGrants::Answer& a)
                                   {
                                       json(s, a.status, a.body,
                                            a.status == 503 ? Headers{ { "Retry-After", "5" } } : Headers{});
                                   });
    }
}

// Whether there was such a token is not said.
void OAuthDoor::revoke(const ResponderPtr& s, const Request& r)
{
    const auto f = form(s, r);

    if (!f)
    {
        return;
    }

    m_accounts.clients().revoke(*f, { r.client.address, r.client.network });
    json(s, 200, Json(Json::Object{}));
}
