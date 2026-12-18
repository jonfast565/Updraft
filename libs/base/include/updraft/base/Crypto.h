#pragma once
#include "updraft/base/Export.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::base {

// libsodium behind standard types; byte strings are std::string. Signatures are *detached* Ed25519 signatures over
// the exact raw bytes of a document (manifest.json, channels.json): never sign or verify a re-serialized JSON value.
class UPDRAFT_BASE_EXPORT Crypto {
public:
    struct KeyPair {
        std::string publicKey;   // 32 bytes
        std::string secretKey;   // 64 bytes
    };
    static constexpr std::size_t kPublicKeyBytes = 32, kSecretKeyBytes = 64, kSignatureBytes = 64;

    static bool init();   // idempotent; every function below calls it
    static KeyPair generateKeyPair();
    static std::string sign(std::string_view message, std::string_view secretKey);   // 64 bytes, empty on error
    static bool verify(std::string_view message, std::string_view signature, std::string_view publicKey);

    // Base64 for keys and .sig files. Decoding ignores whitespace, accepts missing padding, rejects anything else,
    // and requires exactly `expectedSize` bytes.
    static std::string toBase64(std::string_view raw);
    static std::optional<std::string> fromBase64(std::string_view text, std::size_t expectedSize);

    static std::string sha256(std::string_view data);      // raw 32 bytes
    static std::string sha256Hex(std::string_view data);   // lower-case hex
    static std::string toHex(std::string_view raw);
};

} // namespace updraft::base
