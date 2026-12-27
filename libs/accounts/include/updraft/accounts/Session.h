// +--------------------------------------------------------------------------------------------------+
// | File:        Session.h                                                                           |
// | Description: One signed-in session on the fleet server, with when it was last used and when it   |
// |              ends.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"

#include <cstdint>
#include <string>

namespace updraft::accounts
{

struct Session
{
    std::string id; // for lists and revoking; not the token
    std::string account;
    std::string method; // "password" or "sso"
    std::string address;
    std::string client;
    std::string amr;     // how the provider says the person signed in ("pwd mfa"), "" when it did not
    std::string refresh; // the provider's refresh token sealed under the session's own token, "" = none
    std::int64_t created = 0;
    std::int64_t lastUsed = 0;
    std::int64_t expires = 0;
    std::int64_t renewBy = 0; // company sign-ins: past this the provider must confirm the person again; 0 = never
};

} // namespace updraft::accounts
