// +--------------------------------------------------------------------------------------------------+
// | File:        RecoveryCode.h                                                                      |
// | Description: What a person writes down once: the secret that opens every backup made for it.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/keys/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::keys
{

// What a person writes down once: the secret that opens every backup made for it. 32 letters and digits and 4 that
// catch a typo, in groups of four; I, L, O and U are left out, and 0/O and 1/I/L are read as the same.
class UPDRAFT_KEYS_EXPORT RecoveryCode
{
public:
    static std::string make();
    static std::optional<std::string> read(std::string_view typed); // as make() wrote it; nullopt when it can't be one
    static std::string publicKey(const std::string& code);          // what backups are sealed to: it opens nothing

private:
    static std::string checkOf(const std::string& secret);
};

} // namespace updraft::keys
