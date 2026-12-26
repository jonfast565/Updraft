#pragma once
#include "updraft/accounts/AccessKey.h"
#include "updraft/accounts/Export.h"

#include <set>
#include <string>
#include <string_view>

namespace updraft::accounts {

// The address of a server for OAuth: who it says to be, and what its tokens are for. Written one way, because clients compare it letter by letter.
class UPDRAFT_ACCOUNTS_EXPORT OAuthAddress {
public:
    static std::string issuer(const std::string &url);            // "https://fleet.example.com:8444"; "" when that is no server's address
    static bool isResource(const std::string &asked, const std::string &issuer);   // whether a client's `resource` is this server's /mcp
};

// What a program asks for when it sends somebody's browser to the sign-in page (OAuth 2.1, with PKCE, for a resource): the query of
// GET /oauth/authorize. Two kinds of problems: with one of the first the program isn't known to be who it says, so the person is told and the browser goes
// nowhere; one of the second is for the program to hear, once it is known where its answers may go.
struct UPDRAFT_ACCOUNTS_EXPORT AuthorizeRequest {
    std::string client, redirect, state, challenge;
    std::set<KeyScope> scopes;                                    // always with Read
    std::string unusable;                                         // "" or why the person is told
    std::string error, why;                                       // "" or the code of the standard, and the reason

    static AuthorizeRequest parse(std::string_view query, const std::string &issuer);
    void takeScopes(const std::string &text);                     // `error` when one of them can't be asked for

private:
    void refuse(const char *code, const char *reason);
};

} // namespace updraft::accounts
