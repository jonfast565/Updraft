#pragma once
#include "updraft/accounts/Export.h"

#include <string_view>
#include <vector>

namespace updraft::accounts {

// Who may call an admin endpoint.
enum class Access {
    Open,           // before signing in: the sign-in steps themselves
    Renewal,        // a session token, also one whose company sign-in is due for renewal
    SignedIn,       // anyone signed in, also while a password change or second factor is still owed; the shared token
    OwnAccount,     // as SignedIn, for the steps that settle what is owed; needs an account
    OwnAccountFull, // an account that owes nothing
    Viewer,
    Operator,
    Admin,          // of accounts and the server, and what can't be undone: a person's admin account, never the shared token
    Approving,        // as Admin, with a second factor shown lately: what makes the server sign, or changes who may
    Automatic,      // only a program, with an access key that an admin made for that: a command nobody signs. A person signs their own
};

struct Endpoint {
    std::string_view method, pattern;   // "*" in a pattern stands for one path segment
    Access access;
};

// The one list of the admin API's endpoints and who may call each. FleetServer asks it before any handler runs and refuses
// what is not listed, so a new endpoint without a row cannot be reached.
class UPDRAFT_ACCOUNTS_EXPORT EndpointTable {
public:
    struct Match {
        const Endpoint *endpoint = nullptr;   // null: refused
        bool pathKnown = false;               // the path exists, for another method
    };
    static const std::vector<Endpoint> &all();
    static Match find(std::string_view method, std::string_view path);
    static bool matches(std::string_view pattern, std::string_view path);
};

} // namespace updraft::accounts
