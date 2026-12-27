// +--------------------------------------------------------------------------------------------------+
// | File:        Handshake.h                                                                         |
// | Description: X25519 (libsodium's crypto_kx) between the console's one-time key, which the signed |
// |              grant names, and the machine's.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sealed/Export.h"
#include "updraft/sealed/Hello.h"
#include "updraft/sealed/SecureChannel.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::sealed
{

// X25519 (libsodium's crypto_kx) between the console's one-time key, which the signed grant names, and the machine's.
class UPDRAFT_SEALED_EXPORT Handshake
{
public:
    // exported itself: MSVC does not export a nested type with its class
    struct UPDRAFT_SEALED_EXPORT KeyPair
    {
        std::string publicKey;
        std::string secretKey;
        ~KeyPair(); // overwrites the secret one
        static KeyPair make();
        static KeyPair of(std::string secretKey); // of 32 bytes that were worked out elsewhere (libs/legacy)
    };

    struct Keys
    {
        SecureChannel channel;
        std::string code; // six digits both screens show; only the holders of the two secret keys can work it out
    };

    static std::string encode(const Hello& h);
    static std::optional<Hello> decode(std::string_view bytes);

    static std::optional<Keys> host(const KeyPair& mine, std::string_view viewerKey, std::string_view transcript);
    static std::optional<Keys> viewer(const KeyPair& mine, std::string_view hostKey, std::string_view transcript);

private:
    static bool sodiumReady();

    static Keys derive(std::string send, std::string receive, bool host, std::string_view transcript);
};

} // namespace updraft::sealed
