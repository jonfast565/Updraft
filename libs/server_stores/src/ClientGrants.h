// +--------------------------------------------------------------------------------------------------+
// | File:        ClientGrants.h                                                                      |
// | Description: The programs that people connected to /mcp on the sign-in page (OAuthDoor.h), and   |
// |              their tokens: allow() somebody said yes -> a code for the program, good once and    |
// |              for a minute token() POST /oauth/token -> an access token for 15 minutes, and a     |
// |              refresh token that is worth one use revoke() POST /oauth/revoke holder() whose      |
// |              access token a request shows A code or a refresh token that comes a second time has |
// |              been copied, so its grant ends.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/AccountAdmin.h"
#include "updraft/accounts/ClientGrant.h"
#include "updraft/accounts/ClientGrantStore.h"
#include "updraft/accounts/SsoSignIn.h"
#include "updraft/base/FormFields.h"
#include "updraft/base/Json.h"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>

// The programs that people connected to /mcp on the sign-in page (OAuthDoor.h), and their tokens:
//
//   allow()     somebody said yes                 -> a code for the program, good once and for a minute
//   token()     POST /oauth/token                 -> an access token for 15 minutes, and a refresh token that is worth
//   one use revoke()    POST /oauth/revoke
//   holder()    whose access token a request shows
//
// A code or a refresh token that comes a second time has been copied, so its grant ends. Of a company account the
// provider is asked again at each refresh; when it says no, the grant ends. Used under the server's lock, the workers'
// last steps too.
class ClientGrants
{
public:
    using Account = updraft::accounts::Account;
    using ClientGrant = updraft::accounts::ClientGrant;
    using FormFields = updraft::base::FormFields;
    static constexpr std::int64_t kCodeLife = 60;

    struct Around
    {
        updraft::accounts::AccountStore& store;
        updraft::accounts::AccountAdmin& admin;
        std::function<updraft::accounts::SsoSignIn*()> company; // null without one
        std::function<bool(const Account&)> passwordAllowed;
        std::function<std::string(const Account&)> owes;
        std::function<std::int64_t()> now;
    };

    explicit ClientGrants(Around around);

    struct Asked
    {
        // as ClientGrant, and what the code is tied to
        std::string client;
        std::string name;
        std::string backTo;
        std::string redirect;
        std::string challenge;
        std::set<updraft::accounts::KeyScope> scopes;
        bool refreshes = false; // the program can use a refresh token
    };

    struct Allowed
    {
        std::string code;
        std::string problem;
    };

    // `s`: the sign-in it goes by, which is over with this. `provider`: the company's refresh token, "" = none.
    Allowed allow(const Account& a, const updraft::accounts::Session& s, const std::string& provider,
                  const Asked& asked, const std::string& address);

    struct From
    {
        std::string address;
        std::string network;
    };

    struct Answer
    {
        int status = 200;
        updraft::base::Json body;
    };

    void token(const FormFields& f, const From& from, const std::string& resource, std::function<void(Answer)> done);
    void revoke(const FormFields& f, const From& from);
    std::optional<std::pair<ClientGrant, Account>> holder(const std::string& access) const;

    const updraft::accounts::ClientGrantStore& store() const { return m_grants; }

private:
    using Json = updraft::base::Json;
    using Done = std::function<void(Answer)>;

    struct Code
    {
        std::string grant;
        std::string client;
        std::string redirect;
        std::string challenge;
        // confirmed: how long the sign-in behind it stands; 0 = no limit
        std::int64_t until = 0;
        std::int64_t confirmed = 0;
        bool refreshes = false;
        bool used = false;
    };

    static Answer refused(const char* error, const std::string& why, int status = 400);
    std::optional<Account> accountOf(const ClientGrant& g) const; // who may still use it
    void redeem(const FormFields& f, const From& from, const Done& done);
    void refresh(const FormFields& f, const From& from, const Done& done);
    void askCompany(const ClientGrant& g, const Account& a, const std::string& token, const From& from,
                    const Done& done);
    // `provider`: the company's refresh token as it is now. `confirmed`: as in Code.
    Answer issue(ClientGrant g, const std::string& refresh, const std::string& provider, std::int64_t confirmed);
    void end(const ClientGrant& g, const std::string& who, const std::string& why, const From& from);
    static std::string sealed(const std::string& provider, const std::string& under, const std::string& account);
    static std::string opened(const std::string& sealed, const std::string& under, const std::string& account);

    Around m_around;
    updraft::accounts::ClientGrantStore m_grants;
    std::map<std::string, Code> m_codes; // by hash
    std::set<std::string> m_renewing;    // grants whose provider is being asked
};
