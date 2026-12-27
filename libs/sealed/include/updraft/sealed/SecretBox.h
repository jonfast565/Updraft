// +--------------------------------------------------------------------------------------------------+
// | File:        SecretBox.h                                                                         |
// | Description: Encryption with a shared key (XChaCha20-Poly1305, a random nonce in front).         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sealed/Export.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::sealed
{

// Encryption with a shared key (XChaCha20-Poly1305, a random nonce in front). `about` is not hidden and not in the
// result: it must be the same to open it, so a box cannot be passed off as belonging to something else.
class UPDRAFT_SEALED_EXPORT SecretBox
{
public:
    static constexpr std::size_t kKeyBytes = 32;
    static constexpr std::size_t kOverhead = 24 + 16;
    static std::string seal(std::string_view key, std::string_view about, std::string_view plain); // "" on error
    static std::optional<std::string> open(std::string_view key, std::string_view about, std::string_view box);

private:
    static const unsigned char* u(std::string_view s);
    static unsigned char* u(std::string& s);
    static bool sodiumReady();
};

} // namespace updraft::sealed
