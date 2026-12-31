// +--------------------------------------------------------------------------------------------------+
// | File:        Admin.h                                                                             |
// | Description: The admin API of one server, with one token.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "HttpSync.h"
#include "updraft/base/Json.h"
#include "updraft/io/HttpRequest.h"

#include <cstdio>
#include <cstdlib>
#include <map>

// The admin API of one server, with one token.
class Admin
{
public:
    Admin(std::string server, std::string token)
        : m_server(std::move(server)),
          m_token(std::move(token))
    {}

    // One call; nullopt (and *error) when it can't be made or the server says no. `raw` leaves the text as the server
    // sent it, for an answer that is not printed.
    std::optional<updraft::base::Json> call(const std::string& method, const std::string& path, const std::string& body,
                                            std::string* error, const std::map<std::string, std::string>& query = {},
                                            bool raw = false) const;

    mutable bool answered = false; // the last call got an answer, whatever it said

private:
    static std::string baseOf(const std::string& server); // without a query and the slashes at its end
    static std::string queryText(const std::map<std::string, std::string>& query);
    static updraft::base::Json parsed(const std::string& text, bool raw);
    static std::string errorOf(const HttpSync::Reply& reply, const updraft::base::Json& json);
    updraft::io::HttpRequest request(const std::string& method, const std::string& url, const std::string& body) const;

    // Asks for the code, up to three times. Without a terminal there is nobody to ask: a program uses an access key.
    bool confirm(const std::string& base) const;

    // A company sign-in the provider has to confirm again.
    bool renew(const std::string& base) const;

    std::string m_server;
    std::string m_token;
};
