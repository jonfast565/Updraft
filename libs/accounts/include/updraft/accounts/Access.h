// +--------------------------------------------------------------------------------------------------+
// | File:        Access.h                                                                            |
// | Description: Who may call an admin endpoint.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"

namespace updraft::accounts
{

// Who may call an admin endpoint.
enum class Access
{
    Open,           // before signing in: the sign-in steps themselves
    Renewal,        // a session token, also one whose company sign-in is due for renewal
    SignedIn,       // anyone signed in, also while a password change or second factor is still owed; the shared token
    OwnAccount,     // as SignedIn, for the steps that settle what is owed; needs an account
    OwnAccountFull, // an account that owes nothing
    Viewer,
    Operator,
    Admin,     // of accounts and the server, and what can't be undone: a person's admin account, never the shared token
    Approving, // as Admin, with a second factor shown lately: what makes the server sign, or changes who may
    // only a program, with an access key that an admin made for that: a command nobody signs. A person signs their own
    Automatic,
};

} // namespace updraft::accounts
