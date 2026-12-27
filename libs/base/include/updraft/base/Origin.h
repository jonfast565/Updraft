// +--------------------------------------------------------------------------------------------------+
// | File:        Origin.h                                                                            |
// | Description: A server's address reduced to what tells it from another: scheme, host and port.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <string>
#include <string_view>

namespace updraft::base
{

// A server's address reduced to what tells it from another: scheme, host and port. Upper case, a default port written
// out or left out, a trailing dot on the host and any path make no difference; another name for the same machine does.
class UPDRAFT_BASE_EXPORT Origin
{
public:
    static std::string of(std::string_view url);     // "https://fleet.example.com:443"; "" when it is no server address
    static std::string digest(std::string_view url); // SHA-256 of it, base64url (43 characters); "" likewise
    static std::string tag(std::string_view url);    // 128 bits of it in hex, for a path
};

} // namespace updraft::base
