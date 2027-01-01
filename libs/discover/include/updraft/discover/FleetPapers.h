// +--------------------------------------------------------------------------------------------------+
// | File:        FleetPapers.h                                                                       |
// | Description: What a server hands to a machine that has a code and knows no root yet: the fleet's |
// |              root certificates and its trust file.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/discover/Answer.h"
#include "updraft/discover/Export.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/model/Trust.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::discover
{

// What a server hands to a machine that has a code and knows no root yet: the fleet's root certificates and its trust
// file. None of it is believed because a server says so: the code's secret half, which no server knows, says which
// root it is, and that root's signature does the rest.
//
//   POST /v1/fleet {"code": "<hash>"}  -> {"roots": ["<base64>", ...], "check", "trust": {"file", "signature",
//   "roots"}, "server"?: {"account", "check"}}
class UPDRAFT_DISCOVER_EXPORT FleetPapers
{
public:
    static constexpr const char* kPath = "/v1/fleet";
    static constexpr std::size_t kMaxBytes = 512 * 1024;
    static constexpr std::size_t kMaxRoots = 16;
    static constexpr std::size_t kMaxRoot = 8 * 1024;

    std::vector<std::string> roots; // certificates (DER), oldest first
    std::string check;              // EnrollCode::rootCheck(), "" = the code was made without one
    std::string account;            // of the server that the code vouches for, "" = of none
    std::string serverCheck;        // EnrollCode::serverCheck()
    std::string trust;              // trust.json, its signature and roots.json, as they are published
    std::string signature;
    std::string chain;

    base::Json toJson() const;
    static std::optional<FleetPapers> read(const base::Json& json);

    // The root that whoever made the code meant; "" when it is none of these.
    std::string rootFor(const EnrollCode& code) const;

    struct Proven
    {
        std::string root; // the certificate (DER)
        Trust trust;      // with the trust file
    };

    // Whether these are the papers of the fleet the code is for, and whoever answered is one of its servers.
    // `machineId`: what this computer's id is made from. nullopt with *why.
    std::optional<Proven> prove(const EnrollCode& code, const Answer& answer, const std::string& machineId,
                                base::TimePoint now, std::string* why) const;
};

} // namespace updraft::discover
