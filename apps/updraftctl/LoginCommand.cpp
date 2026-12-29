#include "LoginCommand.h"

#include "FleetProfile.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Process.h"
#include "updraft/base/SecretPrompt.h"
#include "updraft/fleet_client/ApiCalls.h"
#include "updraft/fleet_client/SavedSession.h"
#include "updraft/fleet_client/ServerText.h"
#include "updraft/fleet_client/Session.h"
#include "updraft/fleet_client/SignIn.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <iostream>

using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::fleet_client::ApiCalls;
using updraft::fleet_client::SavedSession;
using updraft::fleet_client::ServerText;
using updraft::fleet_client::Session;
using updraft::fleet_client::SignIn;
using Kind = SignIn::Answer::Kind;

namespace
{

const char* const kUsage = "usage: updraftctl fleet login --server URL [--user NAME | --sso]\n"
                           "       updraftctl fleet logout --server URL\n"
                           "       updraftctl fleet whoami --server URL [--json]\n"
                           "Without --server: $UPDRAFT_FLEET_SERVER, or the server you signed in to last.\n"
                           "The password and code are asked for, or read from standard input, one per line.\n";

}

// One server and an event loop that runs until each answer is in.
struct LoginCommand::Client
{
    const World& world;
    std::string server;
    updraft::io::EventLoop loop;
    updraft::io::CurlHttpClient http{ loop };
    ApiCalls calls{ http };
    SignIn signIn
    {
        loop,
        http,
        "updraftctl"
    };

    Client(const World& w, std::string s)
        : world(w),
          server(std::move(s))
    {}

    int fail(const std::string& why) const
    {
        world.err << "error: " << why << "\n";
        return 1;
    }

    SignIn::Answer wait(const std::function<void(SignIn::Done)>& start)
    {
        SignIn::Answer answer;

        const auto err = [&](const SignIn::Answer& a)
        {
            answer = a;
            loop.stop();
        };

        start(err);
        loop.run();
        return answer;
    }

    int call(const std::string& method, const std::string& path, const std::string& token, const Json& body, Json* out)
    {
        int status = 0;

        const auto onAnswer = [&](int s, const Json& b)
        {
            status = s;

            *out = ServerText::clean(b);

            loop.stop();
        };

        calls.send({ method, server, path, method == "GET" ? std::string() : body.dump(), token }, onAnswer);
        loop.run();
        return status;
    }
};

bool LoginCommand::browse(const std::string& url)
{
    std::string why;

#if defined(__APPLE__)
    return updraft::base::Process::startDetached("/usr/bin/open", { url }, {}, &why);
#elif defined(_WIN32)
    return updraft::base::Process::startDetached("rundll32.exe", { "url.dll,FileProtocolHandler", url }, {}, &why);
#else
    return updraft::base::Process::startDetached("xdg-open", { url }, {}, &why);
#endif
}

std::string LoginCommand::savedToken(const std::string& server)
{
    const auto store = updraft::secret_store::SecretStore::system();

    return SavedSession::token(*store, server).value_or(std::string());
}

int LoginCommand::run(const std::vector<std::string>& args)
{
    using updraft::base::SecretPrompt;
    const auto store = updraft::secret_store::SecretStore::system();

    return run(args,
    {
        *store, SecretPrompt::read, SecretPrompt::readNew, browse, std::cout, std::cerr, FleetProfile::file()
    });
}

int LoginCommand::run(const std::vector<std::string>& args, const World& world)
{
    CommandLine line("updraftctl fleet", "Signing in to a fleet server");

    line.add({ "server", "url", "Fleet server base URL (updraftfleetd)", "" })
        .add({ "user", "name", "login: your user name", "" })
        .add({ "sso", "", "login: sign in through your company, in the browser", "" })
        .add({ "json", "", "whoami: print the server's JSON", "" })
        .positionals(1, 1, "login|logout|whoami");

    std::string why;
    if (!line.parse(args, &why))
    {
        world.err << "error: " << why << "\n" << kUsage;
        return 2;
    }

    if (line.helpRequested())
    {
        world.out << kUsage;
        return 0;
    }

    FleetProfile::fill(&line);

    const std::string verb = line.positional()[0];

    if (!line.isSet("server") || !owns(verb) || (line.isSet("sso") && line.isSet("user")))
    {
        world.err << kUsage;
        return 2;
    }

    Client client(world, line.value("server"));

    if (const std::string bad = client.signIn.setServer(client.server); !bad.empty())
    {
        client.fail(bad);
        return 2;
    }

    if (verb == "logout")
    {
        return logout(client);
    }

    if (verb == "whoami")
    {
        return whoami(client, line.isSet("json"));
    }

    return login(client, line.value("user"), line.isSet("sso"));
}

SignIn::Options LoginCommand::optionsOf(Client& client)
{
    SignIn::Options options;

    const auto take = [&](const SignIn::Options& offered)
    {
        options = offered;
        client.loop.stop();
    };

    client.signIn.options(take);
    client.loop.run();
    return options;
}

std::string LoginCommand::problemOf(const Client& client, const SignIn::Options& options, const std::string& user,
                                    bool sso)
{
    if (!options.reached)
    {
        return "can't reach the fleet server";
    }

    if (!options.fleetServer)
    {
        return "there is no fleet server at this address";
    }

    if (sso && options.ssoName.empty())
    {
        return "this server has no company sign-in";
    }

    if (!sso && user.empty())
    {
        return options.ssoName.empty() ? "say who you are with --user NAME"
                                       : "use --user NAME, or --sso to sign in with " + options.ssoName;
    }

    if (!client.world.store.persistent())
    {
        return "this computer has no secret store to keep a session in, and it is not written to a file; use the console, or give the token of a session in UPDRAFT_FLEET_SESSION";
    }

    return {};
}

int LoginCommand::loginWithCompany(Client& client, const SignIn::Options& options)
{
    const auto open = [&](const std::string& url)
    {
        client.world.err << "Sign in with " << options.ssoName << " in your browser. If it does not open:\n  " << url
                         << "\n";
        client.world.openBrowser(url); // the address is on screen too
        return true;
    };

    const auto start = [&](SignIn::Done done)
    {
        client.signIn.sso(options, open, std::move(done));
    };

    const auto result = client.wait(start);

    return result.kind == Kind::SignedIn ? keep(client, result.session) : client.fail(result.message);
}

int LoginCommand::login(Client& client, const std::string& user, bool sso)
{
    const SignIn::Options options = optionsOf(client);

    if (const std::string problem = problemOf(client, options, user, sso); !problem.empty())
    {
        return client.fail(problem);
    }

    if (sso)
    {
        return loginWithCompany(client, options);
    }

    std::string why;
    const auto password = client.world.secret("Password for " + user, &why);

    if (!password)
    {
        return client.fail(why);
    }

    const auto signInWithPassword = [&](SignIn::Done done)
    {
        client.signIn.password(user, *password, SavedSession::device(client.world.store, client.server, user),
                               std::move(done));
    };

    auto result = client.wait(signInWithPassword);

    if (result.kind == Kind::CodeNeeded)
    {
        const auto code = client.world.secret("Code from your authenticator app, or a recovery code", &why);

        if (!code)
        {
            return client.fail(why);
        }

        const auto start = [&](SignIn::Done done)
        {
            client.signIn.code(result.challenge, *code, std::move(done));
        };

        result = client.wait(start);
    }

    if (result.kind != Kind::SignedIn)
    {
        return client.fail(result.message);
    }

    SavedSession::keepDevice(client.world.store, client.server, user, result.device);

    if (result.session.owes == "password")
    {
        return choosePassword(client, result.session, *password);
    }

    return keep(client, result.session);
}

// The first password came from an admin; this one is the person's own.
int LoginCommand::choosePassword(Client& c, Session session, const std::string& current)
{
    std::string why;

    c.world.err << "Your password was set by an admin. Choose your own (at least 12 characters).\n";

    const auto fresh = c.world.newSecret("New password", &why);

    if (!fresh)
    {
        return c.fail(why);
    }

    Json answer;

    const int status = c.call("POST", "/admin/session/password", session.token,
                              Json().set("current", current).set("new", *fresh), &answer);
    if (status != 200)
    {
        return c.fail(answer["message"].asString().empty() ? "the password was not changed"
                                                           : answer["message"].asString());
    }

    return keep(c, Session::read(answer));
}

int LoginCommand::keep(Client& c, const Session& session)
{
    if (!SavedSession::keep(c.world.store, c.server, session.token))
    {
        Json ignored;

        c.call("DELETE", "/admin/session", session.token, Json::Object(), &ignored); // nobody could use it again
        return c.fail("the session could not be kept in " + c.world.store.describe());
    }

    FleetProfile::remember(c.world.profile, c.server);
    c.world.out << "signed in as " << ServerText::line(session.label()) << ", " << ServerText::line(session.role)
                << "; kept in " << c.world.store.describe() << "\n";

    if (session.owes == "two-factor")
    {
        c.world.err
            << "note: your role needs a second factor. Sign in with the console once to set it up; until then the server refuses everything else.\n";
    }

    return 0;
}

int LoginCommand::logout(Client& c)
{
    const auto token = SavedSession::token(c.world.store, c.server);

    if (!token)
    {
        return c.fail("you are not signed in to " + c.server);
    }

    Json answer;
    const int status = c.call("DELETE", "/admin/session", *token, Json::Object(), &answer);

    SavedSession::forget(c.world.store, c.server);
    FleetProfile::forget(c.world.profile, c.server);

    if (status == 0)
    {
        return c.fail("forgotten here, but the server could not be reached: the session there ends when it runs out");
    }

    c.world.out << "signed out\n";

    const std::string url = answer["sign_out_url"].asString();
    if (!url.empty() && SignIn::safeToOpen(url, c.server))
    {
        c.world.err << "Signing out of your company's page too:\n  " << url << "\n";
        c.world.openBrowser(url);
    }

    return 0;
}

int LoginCommand::whoami(Client& c, bool json)
{
    const auto token = SavedSession::token(c.world.store, c.server);

    if (!token)
    {
        return c.fail("you are not signed in to " + c.server + " (updraftctl fleet login)");
    }

    Json answer;
    int status = c.call("GET", "/admin/session", *token, {}, &answer);

    if (status == 401 && answer["renew"].asBool())
    {
        status = c.call("POST", "/admin/session/renew", *token, Json::Object(), &answer);
    }

    if (status == 0)
    {
        return c.fail("can't reach the fleet server");
    }

    if (status != 200)
    {
        return c.fail(status == 401 ? "your session has ended; sign in again (updraftctl fleet login)"
                                    : answer["message"].asString());
    }

    if (json)
    {
        c.world.out << answer.dump(4) << "\n";
        return 0;
    }

    const Session session = Session::read(answer);

    c.world.out << session.label() << ", " << session.role << " on " << c.server
                << (session.method == "sso" ? " (company sign-in)"
                    : session.secondFactor  ? " (password and code)"
                                            : " (password)")
                << "\n";
    return 0;
}
