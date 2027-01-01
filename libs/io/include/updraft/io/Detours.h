// +--------------------------------------------------------------------------------------------------+
// | File:        Detours.h                                                                           |
// | Description: Servers that are somewhere else than their address says: everything this program    |
// |              asks of one goes to where it was found, over HTTP and WebSockets alike, and whoever |
// |              asks needs not know.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"

#include <optional>
#include <string>

namespace updraft::io
{

// Servers that are somewhere else than their address says: everything this program asks of one goes to where it was
// found, over HTTP and WebSockets alike, and whoever asks needs not know. An entry is made only for a server that
// proved itself (discover::Answer). One table for the whole program; any thread.
class UPDRAFT_IO_EXPORT Detours
{
public:
    struct Way
    {
        std::string url;
        std::string tls; // SHA-256 of the key its TLS certificate must have, 64 hex digits: that is all that is checked
                         // of it then. "" = it is checked as usual
    };

    // `from` and `to`: servers, as in "https://fleet.example.com:8444". false, and no entry, when one of them is none,
    // or what was asked over TLS would go without.
    static bool set(const std::string& from, Way to);
    static void clear(const std::string& from);
    static std::optional<Way> forUrl(const std::string& url); // nullopt: it goes where it says

    static std::string pin(const std::string& tls); // as curl writes such a key: "sha256//<base64>"

private:
    static std::string webScheme(const std::string& scheme);

    static std::string origin(const std::string& url); // "" when it is no web address
};

} // namespace updraft::io
