#include "updraft/sealed/SecretBox.h"

#include <sodium.h>

namespace updraft::sealed
{

namespace
{

constexpr std::size_t kNonce = crypto_aead_xchacha20poly1305_ietf_NPUBBYTES;
constexpr std::size_t kTag = crypto_aead_xchacha20poly1305_ietf_ABYTES;
static_assert(SecretBox::kKeyBytes == crypto_aead_xchacha20poly1305_ietf_KEYBYTES &&
              SecretBox::kOverhead == kNonce + kTag);

} // namespace

const unsigned char* SecretBox::u(std::string_view s)
{
    return reinterpret_cast<const unsigned char*>(s.data());
}

unsigned char* SecretBox::u(std::string& s)
{
    return reinterpret_cast<unsigned char*>(s.data());
}

bool SecretBox::sodiumReady()
{
    static const bool ok = sodium_init() >= 0;

    return ok;
}

std::string SecretBox::seal(std::string_view key, std::string_view about, std::string_view plain)
{
    if (!sodiumReady() || key.size() != kKeyBytes)
    {
        return {};
    }

    std::string out(plain.size() + kOverhead, '\0');

    randombytes_buf(out.data(), kNonce);

    const bool ok = crypto_aead_xchacha20poly1305_ietf_encrypt(u(out) + kNonce, nullptr, u(plain), plain.size(),
                                                               u(about), about.size(), nullptr, u(out), u(key)) == 0;

    return ok ? out : std::string();
}

std::optional<std::string> SecretBox::open(std::string_view key, std::string_view about, std::string_view box)
{
    if (!sodiumReady() || key.size() != kKeyBytes || box.size() < kOverhead)
    {
        return std::nullopt;
    }

    std::string out(box.size() - kOverhead, '\0');

    const std::string_view text = box.substr(kNonce);
    if (crypto_aead_xchacha20poly1305_ietf_decrypt(u(out), nullptr, nullptr, u(text), text.size(), u(about),
                                                   about.size(), u(box), u(key)) != 0)
    {
        return std::nullopt;
    }

    return out;
}

} // namespace updraft::sealed
