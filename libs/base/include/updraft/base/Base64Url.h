// +--------------------------------------------------------------------------------------------------+
// | File:        Base64Url.h                                                                         |
// | Description: Base64 with the URL-safe alphabet and no padding (RFC 4648 section 5), as JSON web  |
// |              tokens and PKCE use it.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::base
{

// Base64 with the URL-safe alphabet and no padding (RFC 4648 section 5), as JSON web tokens and PKCE use it. Decoding
// is strict: no padding, white space or other characters, and no stray bits, so a value has exactly one spelling.
class UPDRAFT_BASE_EXPORT Base64Url
{
public:
    static std::string encode(std::string_view raw);
    static std::optional<std::string> decode(std::string_view text, std::size_t maxSize);
};

} // namespace updraft::base
