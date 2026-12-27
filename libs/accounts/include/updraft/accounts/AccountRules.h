// +--------------------------------------------------------------------------------------------------+
// | File:        AccountRules.h                                                                      |
// | Description: What a user name, a display name, a password and a key fingerprint may be.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::accounts
{

// What a user name, a display name, a password and a key fingerprint may be. Each check returns "" or the reason.
class UPDRAFT_ACCOUNTS_EXPORT AccountRules
{
public:
    static constexpr std::size_t kMinPassword = 12;   // characters
    static constexpr std::size_t kMaxPassword = 1024; // bytes

    // Lower case; "" when it is not 1 to 64 of a-z, 0-9 and . _ - @ +, starting with a letter or digit.
    static std::string userName(std::string_view typed);
    static std::string checkKeyName(const std::string& name); // of an access key: 1 to 40 characters, plain
    static std::string checkDisplayName(const std::string& name);
    // Length and a list of common ones; no rules about which characters.
    static std::string checkPassword(const std::string& password, const std::string& userName);
    // What is hashed: Unicode's composed form, so the same password typed on another system matches.
    static std::string normalPassword(std::string_view typed);
    static std::string checkFingerprint(const std::string& hex); // "" (none) or 64 lower-case hex digits

private:
    static bool nameChar(char c);
    static bool deceptive(char16_t c);
};

} // namespace updraft::accounts
