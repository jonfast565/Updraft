#pragma once
#include "updraft/base/Export.h"

#include <cstddef>
#include <cstdint>
#include <memory>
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
    static constexpr std::size_t kPublicKeyBytes = 32;
    static constexpr std::size_t kSecretKeyBytes = 64;
    static constexpr std::size_t kSignatureBytes = 64;

    static bool init();   // idempotent; every function below calls it
    static KeyPair generateKeyPair();
    static std::string sign(std::string_view message, std::string_view secretKey);   // 64 bytes, empty on error
    static bool verify(std::string_view message, std::string_view signature, std::string_view publicKey);

    // Base64 for keys and .sig files. Decoding ignores whitespace, accepts missing padding, rejects anything else,
    // and requires exactly `expectedSize` bytes.
    static std::string toBase64(std::string_view raw);
    static std::optional<std::string> fromBase64(std::string_view text, std::size_t expectedSize);
    // Same rules for data of any length up to `maxSize` bytes (signed payloads).
    static std::optional<std::string> fromBase64Up(std::string_view text, std::size_t maxSize);
    static std::string randomBytes(std::size_t n);   // from the system CSPRNG

    static std::string sha256(std::string_view data);      // raw 32 bytes
    static std::string sha256Hex(std::string_view data);   // lower-case hex
    static std::string hmacSha256(std::string_view data, std::string_view key);   // raw 32 bytes; a key of any length
    static std::string toHex(std::string_view raw);
};

// Streaming SHA-256 for data that does not fit in memory.
class UPDRAFT_BASE_EXPORT Sha256 {
public:
    Sha256();
    ~Sha256();
    Sha256(const Sha256 &) = delete;
    Sha256 &operator=(const Sha256 &) = delete;
    void add(std::string_view data);
    std::string finish();   // raw 32 bytes; the hasher is spent afterwards

    // The digest of a whole file (raw 32 bytes) and its size; nullopt when it cannot be read.
    static std::optional<std::string> file(const std::string &path, std::int64_t *size = nullptr);

private:
    struct State;
    std::unique_ptr<State> d;
};

} // namespace updraft::base
