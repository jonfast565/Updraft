// +--------------------------------------------------------------------------------------------------+
// | File:        KeyFingerprint.h                                                                    |
// | Description: A public key's name everywhere outside the trust file itself: the SHA-256 of its 32 |
// |              raw bytes, in lower-case hex.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace updraft
{

// A public key's name everywhere outside the trust file itself: the SHA-256 of its 32 raw bytes, in lower-case hex.
// Keys are always compared by the whole of it; the short form is only for people to read.
class UPDRAFT_MODEL_EXPORT KeyFingerprint
{
public:
    static constexpr std::size_t kLength = 64;
    static std::string of(std::string_view rawPublicKey);
    static bool valid(std::string_view fingerprint);
    static std::string shortForm(std::string_view fingerprint); // the first 16 digits
};

} // namespace updraft
