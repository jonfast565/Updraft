// +--------------------------------------------------------------------------------------------------+
// | File:        OAuthDoor.h                                                                         |
// | Description: Signing in for AI clients (OAuth 2.1, as the Model Context Protocol asks for): a    |
// |              person signs in on a page of this server and allows a program to use mcp in their   |
// |              name, without an access key to copy.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AccountsApi.h"
#include "updraft/accounts/AuthorizeRequest.h"
#include "updraft/accounts/BoundedFetch.h"
#include "updraft/accounts/ClientMetadata.h"
#include "updraft/accounts/RateLimiter.h"
#include "updraft/accounts/SsoSignIn.h"
#include "updraft/accounts/Waiting.h"
#include "updraft/accounts/WorkQueue.h"

#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <string>

// Signing in for AI clients (OAuth 2.1, as the Model Context Protocol asks for): a person signs in on a page of this
// server and allows a program to use
// /mcp in their name, without an access key to copy. Off unless the server is told its public address (--mcp-sign-in).
//
//   GET  /.well-known/oauth-protected-resource[/mcp], /.well-known/oauth-authorization-server
//   GET  /oauth/authorize          a program sent the browser here; the page asks who it is
//   POST /oauth/sign-in, /oauth/code, GET /oauth/company/start, /oauth/company     signing in, by the same ways and
//   limits as in the console GET  /oauth/step               where a sign-in stands
//   POST /oauth/consent            what the program may do; the browser goes back to it with a code
//   POST /oauth/token, /oauth/revoke                                               for the program (ClientGrants.h)
//
// Who a program is comes from the document its client id leads to (ClientMetadata), fetched after the person signed in,
// each time anew. No program is registered here. A sign-in belongs to one browser: each step needs its cookie, and the
// word that only its pages know. It opens a session that is never handed out and ends with the answer. Used under the
// server's lock; the fetching is done outside it.
class OAuthDoor
{
public:
    using Request = updraft::http::Request;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Fetch = std::function<updraft::accounts::BoundedFetch::Reply(updraft::io::HttpRequest)>;

    struct Around
    {
        std::function<void(const ResponderPtr&, const Request&)>
            handle; // the server's door, for somebody not known yet
        updraft::accounts::SignInMethod::Exclusive exclusive;
        std::function<void(const Request&, const std::string& why)> refused; // for the record
        std::function<std::int64_t()> now;
        Fetch fetch; // tests; empty: over https, from public addresses only
    };

    // "" or why the server can't start so. `address`: its public one.
    static std::string problem(const std::string& address, bool mcp,
                               const std::optional<updraft::accounts::SsoConfig>& sso);

    OAuthDoor(AccountsApi& accounts, const std::string& address, Around around,
              updraft::accounts::RateLimiter::Clock clock);
    bool serve(const ResponderPtr& s, const Request& r); // false: not an address of this door
    void stop();                                         // outside the lock, before the accounts go
    // For the WWW-Authenticate of /mcp.
    std::string challenge(bool badToken) const;

    const std::string& issuer() const { return m_issuer; }

private:
    using Json = updraft::base::Json;
    using Fields = updraft::base::FormFields;
    using Headers = updraft::http::Headers;
    using Handler = void (OAuthDoor::*)(const ResponderPtr&, const Request&);
    enum class Stage
    {
        SignIn,
        Code,
        Consent,
        Over
    };

    struct Flow
    {
        std::string network;
        std::string site;
        std::int64_t until = 0;
        // the word its pages know; the hash of the browser's cookie
        std::string id;
        std::string browser;
        updraft::accounts::AuthorizeRequest ask;
        std::optional<updraft::accounts::ClientMetadata> client;
        Stage stage = Stage::SignIn;
        bool busy = false;
        // for the person
        std::string problem;
        std::string heading;
        std::string back;
        std::string challenge; // the second factor's step
        std::string companyState;
        std::string verifier;
        std::string token;  // of the session, which never leaves the server
        std::string device; // for the browser to keep: it signed in before
    };

    static updraft::base::Json words(std::initializer_list<const char*> all);

    static const std::map<std::string, Handler>& handlers();
    static std::string clientHost(const Flow& f);

    void resourceMetadata(const ResponderPtr& s, const Request& r);
    void serverMetadata(const ResponderPtr& s, const Request& r);
    void authorize(const ResponderPtr& s, const Request& r);
    void step(const ResponderPtr& s, const Request& r);
    void signIn(const ResponderPtr& s, const Request& r);
    void code(const ResponderPtr& s, const Request& r);
    void companyStart(const ResponderPtr& s, const Request& r);
    void companyStarted(const std::string& flowId, const ResponderPtr& s,
                        const updraft::accounts::SsoSignIn::Started& st);
    void company(const ResponderPtr& s, const Request& r);
    void consent(const ResponderPtr& s, const Request& r);
    void token(const ResponderPtr& s, const Request& r);
    void revoke(const ResponderPtr& s, const Request& r);

    Flow* flowOf(const Fields& f, const Request& r); // null: unknown, over, or of another browser
    Flow* posted(const ResponderPtr& s, const Request& r, Stage at,
                 std::optional<Fields>* fields);                         // null: answered here
    std::optional<Fields> form(const ResponderPtr& s, const Request& r); // of a program; nullopt: answered here
    bool calledRightly(const Request& r) const;
    bool fromHere(const Request& r) const;
    // One of the console's own sign-in requests, answered now or later.
    void ask(const Request& outer, const std::string& path, const Json& body,
             std::function<void(int status, const Json& answer)> then);
    void answered(const std::string& flow, const ResponderPtr& s, const Request& r, int status, const Json& answer);
    void describe(Flow& f, const ResponderPtr& s, const Request& r);
    void described(const std::string& flow, const ResponderPtr& s, const updraft::accounts::BoundedFetch::Reply& reply);
    void finish(Flow& f, const std::string& heading, const std::string& why, const std::string& back = {});
    std::string backTo(const Flow& f, const std::string& answer) const; // the program's address with what it is told
    void show(const ResponderPtr& s, const Flow& f, const updraft::http::Headers& more = {});
    void onward(const ResponderPtr& s, const std::string& flow, updraft::http::Headers more = {}) const;
    void lost(const ResponderPtr& s) const;
    Headers keepDevice(Flow& f) const;
    void drop(const std::vector<Flow>& gone);
    static void page(const ResponderPtr& s, int status, const std::string& html,
                     const updraft::http::Headers& more = {});
    static void json(const ResponderPtr& s, int status, const Json& body, updraft::http::Headers more = {});
    std::string cookie(const Request& r, const char* name) const;
    std::string setCookie(const char* name, const std::string& value, std::int64_t life) const;

    AccountsApi& m_accounts;
    std::string m_issuer;
    Around m_around;
    updraft::accounts::RateLimiter m_limits;
    updraft::accounts::Waiting<Flow> m_flows
    {
        {
            .perNetwork = 20,
            .perSite = 60,
            .most = 1000
        }
    }; // by the hash of their word
    std::unique_ptr<updraft::accounts::WorkQueue> m_queue;
};
