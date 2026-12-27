// +--------------------------------------------------------------------------------------------------+
// | File:        SignIn.h                                                                            |
// | Description: Signing in to a fleet server, for the console and updraftctl alike: with a password |
// |              and, when the account has one, a code; or through the company's provider in the     |
// |              system browser.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_client/ApiCalls.h"
#include "updraft/fleet_client/Session.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::fleet_client
{

class CallbackListener;

// Signing in to a fleet server, for the console and updraftctl alike: with a password and, when the account has one, a
// code; or through the company's provider in the system browser. Every callback runs on the scheduler's thread.
class UPDRAFT_FLEET_CLIENT_EXPORT SignIn
{
public:
    SignIn(io::Scheduler& scheduler, io::HttpClient& http,
           std::string client); // `client` names this program in the session list
    ~SignIn();
    SignIn(const SignIn&) = delete;
    SignIn& operator=(const SignIn&) = delete;

    std::string setServer(const std::string& base); // "" or why not

    const std::string& server() const { return m_base; }

    struct Options
    {
        bool reached = false;
        bool accounts = false; // false: a server from before accounts, which knows the shared token only
        bool ssoOnly = false;
        std::string ssoName; // "" = no company sign-in
        std::vector<int> ssoPorts;
    };

    void options(std::function<void(const Options&)> done);

    struct Answer
    {
        enum class Kind
        {
            SignedIn,
            CodeNeeded,
            Failed
        } kind = Kind::Failed;
        Session session;
        std::string device;    // to keep with SavedSession::keepDevice
        std::string challenge; // CodeNeeded: hand it to code()
        std::string message;   // Failed
        bool restart = false;  // Failed: the code step is over, start again with the password
    };

    using Done = std::function<void(const Answer&)>;
    void password(const std::string& user, const std::string& password, const std::string& device, Done done);
    void code(const std::string& challenge, const std::string& code, Done done);

    // The shared admin token, tried on the server before anything is kept. A server from before accounts takes any
    // here.
    void sharedToken(const std::string& token, Done done);

    // Opens the provider's page with `openBrowser` and waits for the person to come back, at most `wait`.
    using OpenBrowser = std::function<bool(const std::string& url)>;
    void sso(const Options& options, OpenBrowser openBrowser, Done done,
             std::chrono::seconds wait = std::chrono::seconds(180));
    void cancel(); // the company sign-in that is waiting; its `done` does not run
    // https, or http to this machine when the fleet server is on it too: the server chooses the address, so it is
    // checked before a browser gets it.
    static bool safeToOpen(const std::string& url, const std::string& server);
    // The address asks for this very sign-in: one challenge (S256) and one redirect, both ours, and nothing that would
    // have the provider take them from elsewhere.
    static bool asksForOurs(const std::string& url, const std::string& challenge, const std::string& redirect);

private:
    void post(const std::string& path, const base::Json& body, Done done);
    static Answer read(int status, const base::Json& body);
    void returned(const std::string& code, bool refused);
    void end(const Answer& a);

    io::Scheduler& m_scheduler;
    ApiCalls m_calls;
    std::string m_client;
    std::string m_base;
    std::unique_ptr<CallbackListener> m_listener;
    io::Timer m_timeout;
    std::string m_verifier;
    std::string m_state;
    Done m_waiting;                                          // set while a company sign-in is under way
    std::shared_ptr<int> m_round = std::make_shared<int>(0); // which one, for answers that come late
};

} // namespace updraft::fleet_client
