// +--------------------------------------------------------------------------------------------------+
// | File:        UserCommand.h                                                                       |
// | Description: updraftfleetd user ...: accounts from the machine the server runs on, for the first |
// |              account and for lost access.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FleetServer.h"
#include "updraft/accounts/AccountAdmin.h"
#include "updraft/base/CommandLine.h"

#include <functional>
#include <iosfwd>
#include <map>
#include <optional>
#include <string>
#include <vector>

// updraftfleetd user ...: accounts from the machine the server runs on, for the first account and for lost access.
// Whoever can write the server's database may do this; there is no way to do it over the network without an admin
// account. It works on the database, so a running server sees the change at its next request. Passwords come from a
// prompt or standard input, never from an argument.
class UserCommand
{
public:
    static int run(const std::vector<std::string>& args); // the arguments after "user"

private:
    using Admin = updraft::accounts::AccountAdmin;
    using Account = updraft::accounts::Account;
    using OnAccount = std::function<std::string(const Account&)>; // "" or why not
    static updraft::base::CommandLine commandLine();
    static std::optional<std::string> databaseUrl(const updraft::base::CommandLine& c, std::string* why);
    static int act(const updraft::base::CommandLine& line, updraft::accounts::AccountStore& store, Admin& admin);
    static std::map<std::string, OnAccount> accountVerbs(Admin& admin); // `admin` has to outlive them
    static std::string add(const updraft::base::CommandLine& c, Admin& admin, const std::string& name);
    static std::string list(const updraft::accounts::AccountStore& store);
    static std::string setting(Admin& admin, const std::string& name, const std::string& value);
    static std::optional<std::string> newPasswordHash(const std::string& user, std::string* why);
};
