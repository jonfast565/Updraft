// +--------------------------------------------------------------------------------------------------+
// | File:        LoginCommand.h                                                                      |
// | Description: updraftctl fleet login|logout|whoami: signing in to a fleet server from the command |
// |              line.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_client/Session.h"
#include "updraft/fleet_client/SignIn.h"
#include "updraft/secret_store/SecretStore.h"

#include <functional>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

// updraftctl fleet login|logout|whoami: signing in to a fleet server from the command line. The session is kept in the
// system's secret store, where the console keeps it too; other fleet commands use it when no token is given.
class LoginCommand
{
public:
    // What the command needs from the outside; the suites bring their own.
    struct World
    {
        updraft::secret_store::SecretStore& store;
        std::function<std::optional<std::string>(const std::string& prompt, std::string* why)>
            secret; // typed unseen, or from a pipe
        std::function<std::optional<std::string>(const std::string& prompt, std::string* why)> newSecret; // asked twice
        std::function<bool(const std::string& url)> openBrowser;
        std::ostream& out;
        std::ostream& err;
        std::string profile = {}; // where the server signed in to is remembered (FleetProfile); "" = nowhere
    };

    static bool owns(const std::string& verb) { return verb == "login" || verb == "logout" || verb == "whoami"; }

    static int run(const std::vector<std::string>& args); // the arguments after "fleet"
    static int run(const std::vector<std::string>& args, const World& world);

    // The saved session's token for `server`, "" when there is none. Only looks when asked: reading the store may
    // prompt.
    static std::string savedToken(const std::string& server);
    static bool browse(const std::string& url); // one that SignIn::safeToOpen() passed

private:
    struct Client;
    static int login(Client& client, const std::string& user, bool sso);
    static int loginWithCompany(Client& client, const updraft::fleet_client::SignIn::Options& options);
    static updraft::fleet_client::SignIn::Options optionsOf(Client& client);
    // Why this person can't sign in there this way, or "".
    static std::string problemOf(const Client& client, const updraft::fleet_client::SignIn::Options& options,
                                 const std::string& user, bool sso);
    static int logout(Client& c);
    static int whoami(Client& c, bool json);
    static int choosePassword(Client& c, updraft::fleet_client::Session session, const std::string& current);
    static int keep(Client& c, const updraft::fleet_client::Session& session);
};
