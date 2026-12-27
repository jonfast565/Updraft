#include "updraft/fleet_client/SignIn.h"

#include "CallbackListener.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Origin.h"
#include "updraft/base/Secret.h"
#include "updraft/base/TextCodec.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet_client/ServerText.h"

#include <map>

namespace updraft::fleet_client
{

using base::Json;
using Kind = SignIn::Answer::Kind;

SignIn::SignIn(io::Scheduler& scheduler, io::HttpClient& http, std::string client)
    : m_scheduler(scheduler),
      m_calls(http),
      m_client(std::move(client)),
      m_timeout(scheduler)
{}

SignIn::~SignIn()
{
    cancel();
}

std::string SignIn::setServer(const std::string& base)
{
    std::string why = ApiCalls::checkServer(base);

    if (why.empty())
    {
        m_base = base;
    }

    return why;
}

void SignIn::options(std::function<void(const Options&)> done)
{
    m_calls.send({ "GET", m_base, "/admin/sign-in", {}, {} },
                 [done = std::move(done)](int status, const Json& b)
                 {
                     Options o;
                     o.reached = status != 0;
                     o.accounts = status == 200 && b["password"].isBool();
                     o.ssoOnly = b["sso_only"].asBool();
                     o.ssoName = ServerText::line(b["sso"]["name"].asString());

                     for (const Json& p : b["sso"]["redirect_ports"].array())
                     {
                         o.ssoPorts.push_back(int(p.asInt()));
                     }

                     done(o);
                 });
}

SignIn::Answer SignIn::read(int status, const Json& b)
{
    Answer a;
    a.message = ServerText::line(b["message"].asString());
    a.restart = b["restart"].asBool();
    a.challenge = b["challenge"].asString();
    a.device = b["device"].asString();

    if (status == 0)
    {
        a.message = "Can't reach the fleet server.";
    }
    else if (status == 200 && b["code_required"].asBool())
    {
        a.kind = Kind::CodeNeeded;
    }
    else if (status == 200 && !b["token"].asString().empty())
    {
        a.kind = Kind::SignedIn;
        a.session = Session::read(b);
    }
    else if (a.message.empty() || status == 404)
    {
        a.message = "This server does not offer that way of signing in.";
    }

    return a;
}

void SignIn::post(const std::string& path, const Json& body, Done done)
{
    m_calls.send({ "POST", m_base, path, body.dump(), {} },
                 [done = std::move(done)](int status, const Json& b)
                 {
                     done(read(status, b));
                 });
}

void SignIn::password(const std::string& user, const std::string& password, const std::string& device, Done done)
{
    Json b;
    b.set("user", user).set("password", password).set("client", m_client);

    if (!device.empty())
    {
        b.set("device", device);
    }

    post("/admin/session", b, std::move(done));
}

void SignIn::code(const std::string& challenge, const std::string& code, Done done)
{
    post("/admin/session/code", Json().set("challenge", challenge).set("code", code), std::move(done));
}

void SignIn::sharedToken(const std::string& token, Done done)
{
    m_calls.send({ "GET", m_base, "/admin/session", {}, token },
                 [token, done = std::move(done)](int status, const Json& b)
                 {
                     Answer a = read(status, b);

                     if (status == 401 || status == 403)
                     {
                         a.message = "The server refused the admin token.";
                     }

                     if (status == 200 || status == 404)
                     {
                         a = { .kind = Kind::SignedIn };
                         a.session.token = token;
                         a.session.shared = true;
                     }

                     done(a);
                 });
}

bool SignIn::safeToOpen(const std::string& url, const std::string& server)
{
    const auto local = [](const base::Url& u)
    {
        return u.host() == "127.0.0.1" || u.host() == "localhost";
    };

    const auto u = base::Url::parse(url), at = base::Url::parse(server);

    if (!u || !u->hasAuthority() || u->host().empty() || !u->userInfo().empty())
    {
        return false;
    }

    return u->scheme() == "https" || (u->scheme() == "http" && local(*u) && at && local(*at));
}

bool SignIn::asksForOurs(const std::string& url, const std::string& challenge, const std::string& redirect)
{
    const auto u = base::Url::parse(url);
    std::map<std::string, std::vector<std::string>> q;

    for (const std::string& item : base::Text::split(u ? u->query() : std::string(), '&'))
    {
        const std::size_t eq = item.find('=');
        // some servers read names in any case, so any case counts
        q[base::Text::lower(base::Url::percentDecode(item.substr(0, eq)))].push_back(
            eq == std::string::npos ? std::string() : base::Url::percentDecode(item.substr(eq + 1)));
    }

    const auto only = [&q](const char* name, const std::string& value)
    {
        return q[name] == std::vector<std::string>{ value };
    };

    return u && !u->hasFragment() && only("code_challenge", challenge) && only("redirect_uri", redirect) &&
           only("code_challenge_method", "S256") && only("response_type", "code") && !q.contains("request") &&
           !q.contains("request_uri");
}

void SignIn::sso(const Options& options, OpenBrowser openBrowser, Done done, std::chrono::seconds wait)
{
    cancel();
    m_waiting = std::move(done);
    // Made for the server we talk to and no other, so one that passes it on gets nowhere with it (accounts::SsoSignIn).
    m_verifier = base::Base64Url::encode(base::Crypto::randomBytes(32)) + "." + base::Origin::digest(m_base);
    const int round = *m_round;
    const std::weak_ptr<int> alive = m_round;
    // the listener's thread only posts; everything else happens on the scheduler's
    m_listener = std::make_unique<CallbackListener>("/callback/" + base::Origin::tag(m_base),
                                                    [this, &s = m_scheduler, alive, round](CallbackListener::Answer a)
                                                    {
                                                        s.post(
                                                            [this, alive, round, a = std::move(a)]
                                                            {
                                                                const auto now = alive.lock();
                                                                if (now && *now == round)
                                                                {
                                                                    returned(a.code, a.refused);
                                                                }
                                                            });
                                                    });

    std::string why;
    if (!m_listener->start(options.ssoPorts, &why))
    {
        return end({ .message = "Can't wait for the browser on this computer: " + why });
    }

    m_timeout.setCallback(
        [this]
        {
            end({ .message = "Nobody came back from the browser in time. Try again." });
        });
    m_timeout.start(wait);
    const std::string challenge = base::Base64Url::encode(base::Crypto::sha256(m_verifier)),
                      redirect = m_listener->redirectUri();
    const Json body = Json().set("challenge", challenge).set("redirect_uri", redirect);
    m_calls.send({ "POST", m_base, "/admin/session/sso/start", body.dump(), {} },
                 [this, alive, round, openBrowser, challenge, redirect](int status, const Json& b)
                 {
                     const auto now = alive.lock();
                     if (!now || *now != round)
                     {
                         return;
                     }

                     const std::string& url = b["url"].asString();
                     m_state = b["state"].asString();

                     if (status != 200 || m_state.empty())
                     {
                         return end(read(status, b));
                     }

                     if (!safeToOpen(url, m_base))
                     {
                         return end({ .message = "The server sent an address that is not safe to open." });
                     }

                     if (!asksForOurs(url, challenge, redirect))
                     {
                         return end(
                             { .message = "The server sent an address for a different sign-in. Nothing was opened." });
                     }

                     m_listener->expect(m_state);

                     if (!openBrowser(url))
                     {
                         end({ .message = "The browser could not be opened." });
                     }
                 });
}

void SignIn::returned(const std::string& code, bool refused)
{
    m_timeout.stop();

    if (refused)
    {
        return end({ .message = "The sign-in was not completed in the browser." });
    }

    const Json body =
        Json().set("state", m_state).set("code", code).set("verifier", m_verifier).set("client", m_client);
    post("/admin/session/sso/finish", body,
         [this, alive = std::weak_ptr<int>(m_round), round = *m_round](const Answer& a)
         {
             const auto now = alive.lock();
             if (now && *now == round)
             {
                 end(a);
             }
         });
}

void SignIn::end(const Answer& a)
{
    const Done done = std::move(m_waiting);
    cancel();

    if (done)
    {
        done(a);
    }
}

void SignIn::cancel()
{
    ++*m_round;
    m_timeout.stop();
    m_waiting = nullptr;
    m_listener.reset();
    base::Secret::wipe(m_verifier);
    m_state.clear();
}

} // namespace updraft::fleet_client
