#include "updraft/base/Secret.h"

#include "updraft/base/Crypto.h"

#include <sodium.h>

namespace updraft::base
{

namespace
{

constexpr std::size_t kNonce = crypto_aead_xchacha20poly1305_ietf_NPUBBYTES;
constexpr std::size_t kTag = crypto_aead_xchacha20poly1305_ietf_ABYTES;

}

const unsigned char* Secret::u(std::string_view s)
{
    return reinterpret_cast<const unsigned char*>(s.data());
}

unsigned char* Secret::u(std::string& s)
{
    return reinterpret_cast<unsigned char*>(s.data());
}

bool Secret::equal(std::string_view a, std::string_view b)
{
    Crypto::init();
    return a.size() == b.size() && sodium_memcmp(a.data(), b.data(), a.size()) == 0;
}

void Secret::wipe(std::string& s)
{
    if (!s.empty())
    {
        sodium_memzero(s.data(), s.size());
    }

    s.clear();
}

std::string Secret::deriveKey(std::string_view secret, std::string_view purpose)
{
    Crypto::init();

    // From the secret itself. Never from its SHA-256: that is what a database keeps to recognise it by.
    std::string input = std::string(purpose) + '\0' + std::string(secret);
    std::string out(kKeyBytes, '\0');

    crypto_generichash(u(out), out.size(), u(input), input.size(), nullptr, 0);
    wipe(input);
    return out;
}

std::string Secret::seal(std::string_view plain, std::string_view key, std::string_view context)
{
    if (key.size() != kKeyBytes)
    {
        return {};
    }

    const std::string nonce = Crypto::randomBytes(kNonce);
    std::string out(plain.size() + kTag, '\0');

    crypto_aead_xchacha20poly1305_ietf_encrypt(u(out), nullptr, u(plain), plain.size(), u(context), context.size(),
                                               nullptr, u(nonce), u(key));
    return nonce + out;
}

std::optional<std::string> Secret::open(std::string_view sealed, std::string_view key, std::string_view context)
{
    if (!Crypto::init() || key.size() != kKeyBytes || sealed.size() < kNonce + kTag)
    {
        return std::nullopt;
    }

    const std::string_view nonce = sealed.substr(0, kNonce);
    const std::string_view body = sealed.substr(kNonce);
    std::string out(body.size() - kTag, '\0');

    if (crypto_aead_xchacha20poly1305_ietf_decrypt(u(out), nullptr, nullptr, u(body), body.size(), u(context),
                                                   context.size(), u(nonce), u(key)) != 0)
    {
        return std::nullopt;
    }

    return out;
}

} // namespace updraft::base
