// +--------------------------------------------------------------------------------------------------+
// | File:        JwsKey.h                                                                            |
// | Description: A public key an identity provider signs tokens with.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/tls_openssl/Export.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::tls
{

// A public key an identity provider signs tokens with. The key decides the algorithm: an RSA key verifies RS256 and
// nothing else, a P-256 key ES256 and nothing else, so nothing in a token can choose another (no "none", no HMAC with
// the public key as its secret).
class UPDRAFT_TLS_OPENSSL_EXPORT JwsKey
{
public:
    enum class Algorithm
    {
        Rs256,
        Es256
    };

    // The big-endian numbers of a JSON web key. RSA: a modulus of 2048 to 8192 bits and an odd exponent.
    static std::optional<JwsKey> rsa(std::string_view modulus, std::string_view exponent, std::string* why);
    static std::optional<JwsKey> p256(std::string_view x, std::string_view y,
                                      std::string* why); // 32 bytes each, on the curve

    Algorithm algorithm() const { return m_algorithm; }

    const char* algorithmName() const { return m_algorithm == Algorithm::Rs256 ? "RS256" : "ES256"; }

    // `signature` as JWS carries it: PKCS #1 v1.5 for RSA, r and s side by side for ECDSA.
    bool verify(std::string_view message, std::string_view signature) const;

private:
    struct Impl;

    static const unsigned char* u(std::string_view s);
    static std::nullopt_t refuse(std::string* why, const char* text);
    static std::string derSignature(std::string_view raw);

    JwsKey(Algorithm a, std::shared_ptr<const Impl> i)
        : m_algorithm(a),
          m(std::move(i))
    {}

    static std::optional<JwsKey> build(Algorithm a, const char* type, void* params, std::string* why);
    Algorithm m_algorithm;
    std::shared_ptr<const Impl> m;
};

} // namespace updraft::tls
