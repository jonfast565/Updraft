// +--------------------------------------------------------------------------------------------------+
// | File:        OAuthAddress.h                                                                      |
// | Description: The address of a server for OAuth: who it says to be, and what its tokens are for.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"

#include <string>

namespace updraft::accounts
{

// The address of a server for OAuth: who it says to be, and what its tokens are for. Written one way, because clients
// compare it letter by letter.
class UPDRAFT_ACCOUNTS_EXPORT OAuthAddress
{
public:
    static std::string
    issuer(const std::string& url); // "https://fleet.example.com:8444"; "" when that is no server's address
    static bool isResource(const std::string& asked,
                           const std::string& issuer); // whether a client's `resource` is this server's /mcp
};

} // namespace updraft::accounts
