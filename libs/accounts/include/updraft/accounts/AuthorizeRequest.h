// +--------------------------------------------------------------------------------------------------+
// | File:        AuthorizeRequest.h                                                                  |
// | Description: What a program asks for when it sends somebody's browser to the sign-in page (OAuth |
// |              2.1, with PKCE, for a resource): the query of GET /oauth/authorize.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"
#include "updraft/accounts/KeyScope.h"

#include <set>
#include <string>
#include <string_view>

namespace updraft::accounts
{

// What a program asks for when it sends somebody's browser to the sign-in page (OAuth 2.1, with PKCE, for a resource):
// the query of GET /oauth/authorize. Two kinds of problems: with one of the first the program isn't known to be who it
// says, so the person is told and the browser goes nowhere; one of the second is for the program to hear, once it is
// known where its answers may go.
struct UPDRAFT_ACCOUNTS_EXPORT AuthorizeRequest
{
    std::string client;
    std::string redirect;
    std::string state;
    std::string challenge;
    std::set<KeyScope> scopes; // always with Read
    std::string unusable;      // "" or why the person is told
    // "" or the code of the standard, and the reason
    std::string error;
    std::string why;

    static AuthorizeRequest parse(std::string_view query, const std::string& issuer);
    void takeScopes(const std::string& text); // `error` when one of them can't be asked for

private:
    void refuse(const char* code, const char* reason);
};

} // namespace updraft::accounts
