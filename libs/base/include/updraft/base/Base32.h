// +--------------------------------------------------------------------------------------------------+
// | File:        Base32.h                                                                            |
// | Description: Base32 (RFC 4648 section 6) without padding: authenticator secrets and recovery     |
// |              codes, which people type.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::base
{

// Base32 (RFC 4648 section 6) without padding: authenticator secrets and recovery codes, which people type.
class UPDRAFT_BASE_EXPORT Base32
{
public:
    static std::string encode(std::string_view raw);
    static std::optional<std::string> decode(std::string_view text); // either case; spaces and dashes ignored
};

} // namespace updraft::base
