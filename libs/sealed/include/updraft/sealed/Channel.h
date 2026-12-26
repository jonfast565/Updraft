#pragma once
#include "updraft/sealed/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::sealed {

// XChaCha20-Poly1305 records in both directions, a key for each. A record is its counter and the sealed bytes; the
// counter must be exactly the next one, so a record that was dropped, repeated, reordered or changed ends the session.
class UPDRAFT_SEALED_EXPORT SecureChannel {
public:
    SecureChannel() = default;
    SecureChannel(std::string sendKey, std::string receiveKey, std::string context);
    ~SecureChannel();
    SecureChannel(SecureChannel &&) = default;
    SecureChannel &operator=(SecureChannel &&) = default;

    std::string seal(std::string_view plain);
    std::optional<std::string> open(std::string_view record);

private:
    std::string m_sendKey, m_receiveKey, m_context;
    std::uint64_t m_sent = 0, m_received = 0;
};

// The first message of a session, from the machine: its one-time key, its own key, and the signature that ties both to
// this session (fleet::MachineKey::transcript).
struct Hello {
    std::string hostKey, machineKey, signature;
};

// X25519 (libsodium's crypto_kx) between the console's one-time key, which the signed grant names, and the machine's.
class UPDRAFT_SEALED_EXPORT Handshake {
public:
    struct UPDRAFT_SEALED_EXPORT KeyPair {   // exported itself: MSVC does not export a nested type with its class
        std::string publicKey, secretKey;
        ~KeyPair();   // overwrites the secret one
        static KeyPair make();
        static KeyPair of(std::string secretKey);   // of 32 bytes that were worked out elsewhere (libs/legacy)
    };
    struct Keys {
        SecureChannel channel;
        std::string code;   // six digits both screens show; only the holders of the two secret keys can work it out
    };
    static std::string encode(const Hello &h);
    static std::optional<Hello> decode(std::string_view bytes);

    static std::optional<Keys> host(const KeyPair &mine, std::string_view viewerKey, std::string_view transcript);
    static std::optional<Keys> viewer(const KeyPair &mine, std::string_view hostKey, std::string_view transcript);

private:
    static Keys derive(std::string send, std::string receive, bool host, std::string_view transcript);
};

} // namespace updraft::sealed
