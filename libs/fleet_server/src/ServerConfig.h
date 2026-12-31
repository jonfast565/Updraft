// +--------------------------------------------------------------------------------------------------+
// | File:        ServerConfig.h                                                                      |
// | Description: The server's settings in a JSON file, for an installed service: its secrets stay    |
// |              out of the command line, where any local user could read them (`sc qc`, `ps`).      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FleetServer.h"

#include <string>

// The server's settings in a JSON file, for an installed service: its secrets stay out of the command line, where any
// local user could read them (`sc qc`, `ps`). Keys mirror the options: bind, port, data, db_url,
// tls, tls_key, trusted_proxies (addresses and networks whose X-Forwarded-For counts), live (the
// transports of the live channel, best first), desk, desk_port, desk_url, updates (a folder), github_api, root (a
// file), old_clients_port, updates_port, gopher_port, updates_bind, sso (accounts::SsoConfig), and the housekeeping
// ones: keep_output_days, max_output_mib, keep_reports_days, keep_commands_days, keep_audit_days, webhook,
// webhook_secret_file, metrics_token_file, syslog. A relative path is beside the file. A key that an earlier version
// wrote by itself is ignored and named at the start: an update must not stop a server.
//
//   {"bind": "127.0.0.1", "port": 8444, "data": "fleet.sqlite"}
class ServerConfig
{
public:
    // The file's settings into *options; false and *why for an unknown key, a wrong type, a bad port or half a TLS
    // pair.
    static bool parse(const std::string& text, const std::string& dir, FleetServer::Options* options, std::string* why);
    // Reads `path` (refused when another user could have written it, or its folder) and parses it.
    static bool load(const std::string& path, FleetServer::Options* o, std::string* why);
    // A first config when there is none: the folder made private to this account (and SYSTEM and Administrators),
    // then localhost only, a SQLite file beside it. An existing file is left as it is.
    static bool createIfMissing(const std::string& path, std::string* why);

private:
    // One key of the config; false and *why when it is unknown or its value is no good.
    static bool set(const std::string& key, const updraft::base::Json& value, const std::string& dir,
                    FleetServer::Options* options, std::string* why);
    static bool housekeeping(const std::string& key, const updraft::base::Json& v, const std::string& dir,
                             FleetServer::Options* o, std::string* why);
    static bool sso(const updraft::base::Json& v, FleetServer::Options* o, std::string* why);

    // Why a key that an earlier version wrote into the file by itself is of no use any more, "" for every other key.
    static std::string retired(const std::string& key);

    static bool fail(std::string* why, const std::string& msg);
};
