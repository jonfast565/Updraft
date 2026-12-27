#include "updraft/base/Secret.h"
#include "updraft/base/Crypto.h"

#include <sodium.h>

namespace updraft::base
{

namespace
{

const unsigned char* u(std::string_view s)
{
    return reinterpret_cast<const unsigned char*>(s.data());
}

unsigned char* u(std::string& s)
{
    return reinterpret_cast<unsigned char*>(s.data());
}

constexpr std::size_t kNonce = crypto_aead_xchacha20poly1305_ietf_NPUBBYTES,
                      kTag = crypto_aead_xchacha20poly1305_ietf_ABYTES;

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
    std::string input = std::string(purpose) + '\0' + std::string(secret), out(kKeyBytes, '\0');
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

    const std::string_view nonce = sealed.substr(0, kNonce), body = sealed.substr(kNonce);
    std::string out(body.size() - kTag, '\0');

    if (crypto_aead_xchacha20poly1305_ietf_decrypt(u(out), nullptr, nullptr, u(body), body.size(), u(context),
                                                   context.size(), u(nonce), u(key)) != 0)
    {
        return std::nullopt;
    }

    return out;
}

PasswordHash::Cost PasswordHash::cheapest()
{
    return { crypto_pwhash_OPSLIMIT_MIN, crypto_pwhash_MEMLIMIT_MIN };
}

std::string PasswordHash::make(std::string_view password, const Cost& cost)
{
    Crypto::init();
    char out[crypto_pwhash_STRBYTES];

    if (crypto_pwhash_str_alg(out, password.data(), password.size(), cost.operations, cost.memoryBytes,
                              crypto_pwhash_ALG_ARGON2ID13) != 0)
    {
        return {};
    }

    return out;
}

bool PasswordHash::matches(const std::string& hash, std::string_view password)
{
    return Crypto::init() && hash.size() < crypto_pwhash_STRBYTES &&
           crypto_pwhash_str_verify(hash.c_str(), password.data(), password.size()) == 0;
}

bool PasswordHash::outdated(const std::string& hash, const Cost& cost)
{
    return Crypto::init() && crypto_pwhash_str_needs_rehash(hash.c_str(), cost.operations, cost.memoryBytes) != 0;
}

} // namespace updraft::base
