// +--------------------------------------------------------------------------------------------------+
// | File:        Totp.h                                                                              |
// | Description: Authenticator codes (TOTP, RFC 6238): HMAC-SHA-1, 30-second steps, six digits,      |
// |              which is what authenticator apps implement.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::base
{

// Authenticator codes (TOTP, RFC 6238): HMAC-SHA-1, 30-second steps, six digits, which is what authenticator apps
// implement. SHA-1's collision weakness does not apply to HMAC.
class UPDRAFT_BASE_EXPORT Totp
{
public:
    static constexpr int kStepSeconds = 30;
    static constexpr int kDigits = 6;

    static std::string newSecret(); // 20 random bytes

    static std::int64_t stepAt(std::int64_t unixSeconds) { return unixSeconds / kStepSeconds; }

    static std::string code(std::string_view secret, std::int64_t step, int digits = kDigits);
    // The step `typed` belongs to: the current one or one either side (clocks drift). It must be later than `lastUsed`,
    // so a code works once. Every candidate is compared, whichever matches.
    static std::optional<std::int64_t> match(std::string_view secret, std::string_view typed, std::int64_t unixSeconds,
                                             std::int64_t lastUsed);
    // otpauth://totp/... for an authenticator app.
    static std::string uri(std::string_view secret, std::string_view issuer, std::string_view account);
    static std::string hmacSha1(std::string_view key, std::string_view message); // raw 20 bytes
};

} // namespace updraft::base
