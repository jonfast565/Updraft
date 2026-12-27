// +--------------------------------------------------------------------------------------------------+
// | File:        NearbyPass.h                                                                        |
// | Description: How a machine shows another one at its site that both are of the same fleet: its    |
// |              certificate, and its signature over what it asks for.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/base/Time.h"
#include "updraft/model/TrustFile.h"

#include <functional>
#include <string>
#include <string_view>

namespace updraft::agent
{

// How a machine shows another one at its site that both are of the same fleet: its certificate, and its signature over
// what it asks for.
//
//   Authorization: Updraft-Nearby <certificate, base64url>.<seconds since 1970>.<signature, base64url>
//
// The certificate counts when a fleet server of the trust file issued it. A header that somebody overheard is good for
// the same package for a few minutes, and whoever overheard it saw that package go by.
class UPDRAFT_AGENT_EXPORT NearbyPass
{
public:
    static constexpr std::chrono::minutes kGoodFor{ 10 };
    using Sign = std::function<std::string(std::string_view text)>; // with the machine's key, as DocumentKind::Nearby

    // `certificate`: DER. "" when it can't be made.
    static std::string header(std::string_view certificate, std::string_view path, base::TimePoint now,
                              const Sign& sign);
    // "" when a machine of this fleet asks for this path, or why not.
    static std::string problem(std::string_view header, std::string_view path, const TrustFile& fleet,
                               base::TimePoint now);

private:
    static std::string signedText(std::string_view path, std::string_view seconds);
    static bool issuedHere(std::string_view certificate, const TrustFile& fleet, base::TimePoint now, std::string* key);
};

} // namespace updraft::agent
