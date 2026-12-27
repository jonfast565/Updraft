// +--------------------------------------------------------------------------------------------------+
// | File:        PasswordHash.h                                                                      |
// | Description: Argon2id password hashes in libsodium's text form, which carries its own salt and   |
// |              cost.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace updraft::base
{

// Argon2id password hashes in libsodium's text form, which carries its own salt and cost.
class UPDRAFT_BASE_EXPORT PasswordHash
{
public:
    struct Cost
    {
        unsigned long long operations = 3;
        std::size_t memoryBytes = 64 * 1024 * 1024;
    };

    static Cost cheapest();                                               // tests: libsodium's minimum
    static std::string make(std::string_view password, const Cost& cost); // "" when the memory is not to be had
    static bool matches(const std::string& hash, std::string_view password);
    static bool outdated(const std::string& hash, const Cost& cost);
};

} // namespace updraft::base
