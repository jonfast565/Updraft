// +--------------------------------------------------------------------------------------------------+
// | File:        SetupCommand.h                                                                      |
// | Description: updraftfleetd setup --config server.json --first first.json: the server's own part  |
// |              of a new fleet, for the console on the same computer ("Set up a fleet").            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

// updraftfleetd setup --config server.json --first first.json: the server's own part of a new fleet, for the console on
// the same computer ("Set up a fleet"). It starts the server once with those settings, so whatever is wrong with them
// shows now, makes the first admin, and prints the request for the certificate of the server's own key:
//
//   first.json  {"user", "name", "password_hash"}   private to its owner; removed once it is read. The password itself
//   never comes here. stdout      {"request": "<certs::Renewal>"}
//
// Like "user add" it goes by who can write the server's database, never by the network. A server that has an account
// already is refused.
class SetupCommand
{
public:
    static int run(const std::vector<std::string>& args); // the arguments after "setup"

private:
    struct First
    {
        std::string user;
        std::string name;
        std::string passwordHash;
    };

    static bool read(const std::string& file, First* first, std::string* why);
    static bool make(const std::string& config, const First& first, std::string* request, std::string* why);
};
