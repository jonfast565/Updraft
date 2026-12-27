// +--------------------------------------------------------------------------------------------------+
// | File:        SealedBox.h                                                                         |
// | Description: Something only one person can open (libsodium's crypto_box_seal: X25519,            |
// |              XSalsa20-Poly1305, a one-time sender key).                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sealed/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::sealed
{

// Something only one person can open (libsodium's crypto_box_seal: X25519, XSalsa20-Poly1305, a one-time sender key).
// It says nothing about who sealed it: anybody with the public key can.
class UPDRAFT_SEALED_EXPORT SealedBox
{
public:
    struct UPDRAFT_SEALED_EXPORT Keys
    {
        std::string publicKey;
        std::string secretKey;
        ~Keys(); // overwrites the secret one
    };

    // The pair that goes with a publisher's Ed25519 secret key: always the same one, so there is no second key to keep,
    // and not the signing key itself. nullopt when that is not a secret key.
    static std::optional<Keys> keysFor(std::string_view approvalKey);
    static std::string seal(std::string_view publicKey, std::string_view plain); // "" on error
    static std::optional<std::string> open(const Keys& keys, std::string_view sealed);

private:
    static const unsigned char* u(std::string_view s);
    static unsigned char* u(std::string& s);
};

} // namespace updraft::sealed
