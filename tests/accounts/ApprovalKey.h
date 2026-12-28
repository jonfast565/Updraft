// +--------------------------------------------------------------------------------------------------+
// | File:        ApprovalKey.h                                                                       |
// | Description: A throwaway signing key.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Base64Url.h"
#include "updraft/base/Json.h"

#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/ecdsa.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <memory>
#include <string>
#include <cstring>

namespace updraft::test
{

// A throwaway signing key.
class ApprovalKey
{
public:
    enum class Kind
    {
        Rsa,
        Ec
    };

    explicit ApprovalKey(Kind kind, std::string id, int bits = 2048)
        : m_kind(kind),
          m_id(std::move(id)),
          m_key(kind == Kind::Rsa ? EVP_PKEY_Q_keygen(nullptr, nullptr, "RSA", std::size_t(bits))
                                  : EVP_PKEY_Q_keygen(nullptr, nullptr, "EC", "P-256"),
                EVP_PKEY_free)
    {}

    std::string sign(const std::string& text) const
    {
        std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
        std::size_t n = 0;
        const auto* in = reinterpret_cast<const unsigned char*>(text.data());

        EVP_DigestSignInit(ctx.get(), nullptr, EVP_sha256(), nullptr, m_key.get());
        EVP_DigestSign(ctx.get(), nullptr, &n, in, text.size());

        std::string out(n, '\0');

        EVP_DigestSign(ctx.get(), reinterpret_cast<unsigned char*>(out.data()), &n, in, text.size());
        out.resize(n);
        return m_kind == Kind::Rsa ? out : raw(out);
    }

    base::Json jwk() const
    {
        base::Json json;

        json.set("kid", m_id).set("use", "sig");

        if (m_kind == Kind::Rsa)
        {
            return json.set("kty", "RSA")
                .set("n", number(OSSL_PKEY_PARAM_RSA_N, 0))
                .set("e", number(OSSL_PKEY_PARAM_RSA_E, 0));
        }

        return json.set("kty", "EC")
            .set("crv", "P-256")
            .set("x", number(OSSL_PKEY_PARAM_EC_PUB_X, 32))
            .set("y", number(OSSL_PKEY_PARAM_EC_PUB_Y, 32));
    }

    std::string modulus() const { return *base::Base64Url::decode(jwk()["n"].asString(), 1024); }

    const std::string& id() const { return m_id; }

    std::string algorithm() const { return m_kind == Kind::Rsa ? "RS256" : "ES256"; }

private:
    std::string number(const char* name, int size) const
    {
        BIGNUM* b = nullptr;

        EVP_PKEY_get_bn_param(m_key.get(), name, &b);

        std::string out(std::size_t(size ? size : BN_num_bytes(b)), '\0');

        BN_bn2binpad(b, reinterpret_cast<unsigned char*>(out.data()), int(out.size()));
        BN_free(b);
        return base::Base64Url::encode(out);
    }

    static std::string raw(const std::string& der)
    {
        const auto* p = reinterpret_cast<const unsigned char*>(der.data());
        std::unique_ptr<ECDSA_SIG, decltype(&ECDSA_SIG_free)> s(d2i_ECDSA_SIG(nullptr, &p, long(der.size())),
                                                                ECDSA_SIG_free);
        std::string out(64, '\0');

        BN_bn2binpad(ECDSA_SIG_get0_r(s.get()), reinterpret_cast<unsigned char*>(out.data()), 32);
        BN_bn2binpad(ECDSA_SIG_get0_s(s.get()), reinterpret_cast<unsigned char*>(out.data()) + 32, 32);
        return out;
    }

    Kind m_kind;
    std::string m_id;
    std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> m_key;
};

} // namespace updraft::test
