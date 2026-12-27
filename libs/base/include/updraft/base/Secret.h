// +--------------------------------------------------------------------------------------------------+
// | File:        Secret.h                                                                            |
// | Description: Handling secret text: comparing without a timing signal, wiping, and sealing one    |
// |              secret under another (libsodium).                                                   |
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

// Handling secret text: comparing without a timing signal, wiping, and sealing one secret under another (libsodium).
class UPDRAFT_BASE_EXPORT Secret
{
public:
    static constexpr std::size_t kKeyBytes = 32;

    // Constant time for equal lengths; the length itself is not hidden.
    static bool equal(std::string_view a, std::string_view b);
    static void wipe(std::string& s); // overwrites, then clears
    // A 32-byte key for one purpose from a high-entropy secret (not from a password).
    static std::string deriveKey(std::string_view secret, std::string_view purpose);
    // XChaCha20-Poly1305 with a random nonce in front. `context` must be the same to open it.
    static std::string seal(std::string_view plain, std::string_view key, std::string_view context);
    static std::optional<std::string> open(std::string_view sealed, std::string_view key, std::string_view context);

private:
    static const unsigned char* u(std::string_view s);
    static unsigned char* u(std::string& s);
};

} // namespace updraft::base
