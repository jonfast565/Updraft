// +--------------------------------------------------------------------------------------------------+
// | File:        Place.h                                                                             |
// | Description: Where a fleet server says it is, and by what it is recognised there.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/discover/Export.h"

#include <optional>
#include <string>

namespace updraft::discover
{

// Where a fleet server says it is, and by what it is recognised there.
struct UPDRAFT_DISCOVER_EXPORT Place
{
    std::string url; // "https://192.0.2.10:8444", nothing behind it; "" = only for old clients
    std::string
        tls; // SHA-256 of its TLS key (SubjectPublicKeyInfo), 64 hex digits; "" = its certificate is checked as usual
    std::string old; // "http://192.0.2.10:8446", for clients that have no TLS; "" = no such door

    base::Json toJson() const;
    static std::optional<Place> read(const base::Json& json); // nullopt when anything in it is not as it must be

    static bool validKey(const std::string& sha256);

    bool operator==(const Place&) const = default;

    static bool isServer(const std::string& text, bool secure);
};

} // namespace updraft::discover
