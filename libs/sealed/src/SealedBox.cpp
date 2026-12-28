#include "updraft/sealed/SealedBox.h"

#include "updraft/base/Crypto.h"

#include <sodium.h>

namespace updraft::sealed
{

namespace
{

bool sodiumReady() // this library may have its own copy of libsodium (see Channel.cpp)
{
    static const bool ok = sodium_init() >= 0;

    return ok;
}

constexpr std::string_view kPurpose = "updraft sealed box v1";

} // namespace

const unsigned char* SealedBox::u(std::string_view s)
{
    return reinterpret_cast<const unsigned char*>(s.data());
}

unsigned char* SealedBox::u(std::string& s)
{
    return reinterpret_cast<unsigned char*>(s.data());
}

SealedBox::Keys::~Keys()
{
    sodium_memzero(secretKey.data(), secretKey.size());
}

std::optional<SealedBox::Keys> SealedBox::keysFor(std::string_view approvalKey)
{
    if (!sodiumReady() || approvalKey.size() != base::Crypto::kSecretKeyBytes)
    {
        return std::nullopt;
    }

    std::string seed = base::Crypto::hmacSha256(kPurpose, approvalKey);

    if (seed.size() != crypto_box_SEEDBYTES)
    {
        return std::nullopt;
    }

    Keys keys
    {
        std::string(crypto_box_PUBLICKEYBYTES, '\0'),
        std::string(crypto_box_SECRETKEYBYTES, '\0')
    };

    crypto_box_seed_keypair(u(keys.publicKey), u(keys.secretKey), u(seed));
    sodium_memzero(seed.data(), seed.size());
    return keys;
}

std::string SealedBox::seal(std::string_view publicKey, std::string_view plain)
{
    if (!sodiumReady() || publicKey.size() != crypto_box_PUBLICKEYBYTES)
    {
        return {};
    }

    std::string out(plain.size() + crypto_box_SEALBYTES, '\0');

    return crypto_box_seal(u(out), u(plain), plain.size(), u(publicKey)) == 0 ? out : std::string();
}

std::optional<std::string> SealedBox::open(const Keys& keys, std::string_view sealed)
{
    if (!sodiumReady() || sealed.size() < crypto_box_SEALBYTES || keys.publicKey.size() != crypto_box_PUBLICKEYBYTES ||
        keys.secretKey.size() != crypto_box_SECRETKEYBYTES)
    {
        return std::nullopt;
    }

    std::string out(sealed.size() - crypto_box_SEALBYTES, '\0');

    if (crypto_box_seal_open(u(out), u(sealed), sealed.size(), u(keys.publicKey), u(keys.secretKey)) != 0)
    {
        return std::nullopt;
    }

    return out;
}

} // namespace updraft::sealed
