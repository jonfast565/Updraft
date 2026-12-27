#include "updraft/tls_openssl/JwsKey.h"

#include "Handles.h"

#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/ecdsa.h>
#include <openssl/param_build.h>

namespace updraft::tls
{

namespace
{

using Number = std::unique_ptr<BIGNUM, Handles::Deleter<BN_free>>;
using Builder = std::unique_ptr<OSSL_PARAM_BLD, Handles::Deleter<OSSL_PARAM_BLD_free>>;
using Params = std::unique_ptr<OSSL_PARAM, Handles::Deleter<OSSL_PARAM_free>>;
using KeyCtx = std::unique_ptr<EVP_PKEY_CTX, Handles::Deleter<EVP_PKEY_CTX_free>>;
using MdCtx = std::unique_ptr<EVP_MD_CTX, Handles::Deleter<EVP_MD_CTX_free>>;
using EcSig = std::unique_ptr<ECDSA_SIG, Handles::Deleter<ECDSA_SIG_free>>;
constexpr std::size_t kCoordinate = 32;

} // namespace

const unsigned char* JwsKey::u(std::string_view s)
{
    return reinterpret_cast<const unsigned char*>(s.data());
}

std::nullopt_t JwsKey::refuse(std::string* why, const char* text)
{
    ERR_clear_error();

    if (why)
    {
        *why = text;
    }

    return std::nullopt;
}

// r and s side by side (JWS) as the DER sequence OpenSSL reads; "" when it is not that.
std::string JwsKey::derSignature(std::string_view raw)
{
    if (raw.size() != 2 * kCoordinate)
    {
        return {};
    }

    EcSig sig(ECDSA_SIG_new());

    BIGNUM* r = BN_bin2bn(u(raw), int(kCoordinate), nullptr);
    BIGNUM* s = BN_bin2bn(u(raw) + kCoordinate, int(kCoordinate), nullptr);
    if (!sig || !r || !s || ECDSA_SIG_set0(sig.get(), r, s) != 1)
    {
        BN_free(r);
        BN_free(s);
        return {};
    }

    unsigned char* out = nullptr;
    const int n = i2d_ECDSA_SIG(sig.get(), &out);
    std::string der = n > 0 ? std::string(reinterpret_cast<char*>(out), std::size_t(n)) : std::string();
    OPENSSL_free(out);
    return der;
}

struct JwsKey::Impl
{
    Handles::Key key;
};

std::optional<JwsKey> JwsKey::build(Algorithm a, const char* type, void* params, std::string* why)
{
    KeyCtx ctx(EVP_PKEY_CTX_new_from_name(nullptr, type, nullptr));
    EVP_PKEY* raw = nullptr;

    if (!ctx || !params || EVP_PKEY_fromdata_init(ctx.get()) != 1 ||
        EVP_PKEY_fromdata(ctx.get(), &raw, EVP_PKEY_PUBLIC_KEY, static_cast<OSSL_PARAM*>(params)) != 1)
    {
        return refuse(why, "the key's numbers do not make a usable key");
    }

    auto impl = std::make_shared<Impl>();
    impl->key.reset(raw);

    KeyCtx check(EVP_PKEY_CTX_new_from_pkey(nullptr, raw, nullptr));
    if (!check || EVP_PKEY_public_check(check.get()) != 1)
    {
        return refuse(why, "the key's numbers do not make a valid public key");
    }

    return JwsKey(a, std::move(impl));
}

std::optional<JwsKey> JwsKey::rsa(std::string_view modulus, std::string_view exponent, std::string* why)
{
    if (modulus.size() > 1024 || exponent.empty() || exponent.size() > 8)
    {
        return refuse(why, "an RSA key of an unusual size");
    }

    Number n(BN_bin2bn(u(modulus), int(modulus.size()), nullptr));
    Number e(BN_bin2bn(u(exponent), int(exponent.size()), nullptr));

    if (!n || !e || BN_num_bits(n.get()) < 2048)
    {
        return refuse(why, "an RSA key under 2048 bits");
    }

    if (!BN_is_odd(e.get()) || BN_is_one(e.get()))
    {
        return refuse(why, "an RSA key with a bad exponent");
    }

    Builder b(OSSL_PARAM_BLD_new());

    if (!b || !OSSL_PARAM_BLD_push_BN(b.get(), OSSL_PKEY_PARAM_RSA_N, n.get()) ||
        !OSSL_PARAM_BLD_push_BN(b.get(), OSSL_PKEY_PARAM_RSA_E, e.get()))
    {
        return refuse(why, "out of memory");
    }

    const Params p(OSSL_PARAM_BLD_to_param(b.get()));
    return build(Algorithm::Rs256, "RSA", p.get(), why);
}

std::optional<JwsKey> JwsKey::p256(std::string_view x, std::string_view y, std::string* why)
{
    if (x.size() != kCoordinate || y.size() != kCoordinate)
    {
        return refuse(why, "a P-256 key whose coordinates are not 32 bytes");
    }

    const std::string point = '\x04' + std::string(x) + std::string(y);
    Builder b(OSSL_PARAM_BLD_new());

    if (!b || !OSSL_PARAM_BLD_push_utf8_string(b.get(), OSSL_PKEY_PARAM_GROUP_NAME, "prime256v1", 0) ||
        !OSSL_PARAM_BLD_push_octet_string(b.get(), OSSL_PKEY_PARAM_PUB_KEY, point.data(), point.size()))
    {
        return refuse(why, "out of memory");
    }

    const Params p(OSSL_PARAM_BLD_to_param(b.get()));
    return build(Algorithm::Es256, "EC", p.get(), why);
}

bool JwsKey::verify(std::string_view message, std::string_view signature) const
{
    const std::string der = m_algorithm == Algorithm::Es256 ? derSignature(signature) : std::string(signature);
    MdCtx ctx(EVP_MD_CTX_new());
    const bool ok = !der.empty() && ctx &&
                    EVP_DigestVerifyInit(ctx.get(), nullptr, EVP_sha256(), nullptr, m->key.get()) == 1 &&
                    EVP_DigestVerify(ctx.get(), u(der), der.size(), u(message), message.size()) == 1;
    ERR_clear_error();
    return ok;
}

} // namespace updraft::tls
