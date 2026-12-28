#include "updraft/base/Crypto.h"

#include "SodiumBytes.h"

#include <sodium.h>

namespace updraft::base
{

bool Crypto::init()
{
    static const bool ok = sodium_init() >= 0;

    return ok;
}

Crypto::KeyPair Crypto::generateKeyPair()
{
    init();

    KeyPair kp{ std::string(crypto_sign_PUBLICKEYBYTES, '\0'), std::string(crypto_sign_SECRETKEYBYTES, '\0') };

    crypto_sign_keypair(SodiumBytes::u(kp.publicKey), SodiumBytes::u(kp.secretKey));
    return kp;
}

Crypto::KeyPair Crypto::keyPairFrom(std::string_view seed)
{
    init();

    if (seed.size() != crypto_sign_SEEDBYTES)
    {
        return {};
    }

    KeyPair kp{ std::string(crypto_sign_PUBLICKEYBYTES, '\0'), std::string(crypto_sign_SECRETKEYBYTES, '\0') };

    crypto_sign_seed_keypair(SodiumBytes::u(kp.publicKey), SodiumBytes::u(kp.secretKey), SodiumBytes::u(seed));
    return kp;
}

std::string Crypto::sign(std::string_view message, std::string_view secretKey)
{
    if (!init() || secretKey.size() != crypto_sign_SECRETKEYBYTES)
    {
        return {};
    }

    std::string sig(crypto_sign_BYTES, '\0');

    crypto_sign_detached(SodiumBytes::u(sig), nullptr, SodiumBytes::u(message), message.size(),
                         SodiumBytes::u(secretKey));
    return sig;
}

bool Crypto::verify(std::string_view message, std::string_view signature, std::string_view publicKey)
{
    if (!init() || signature.size() != crypto_sign_BYTES || publicKey.size() != crypto_sign_PUBLICKEYBYTES)
    {
        return false;
    }

    return crypto_sign_verify_detached(SodiumBytes::u(signature), SodiumBytes::u(message), message.size(),
                                       SodiumBytes::u(publicKey)) == 0;
}

std::string Crypto::toBase64(std::string_view raw)
{
    init();

    std::string out(sodium_base64_encoded_len(raw.size(), sodium_base64_VARIANT_ORIGINAL), '\0');

    sodium_bin2base64(out.data(), out.size(), SodiumBytes::u(raw), raw.size(), sodium_base64_VARIANT_ORIGINAL);
    out.resize(out.size() - 1); // the terminating NUL
    return out;
}

namespace
{

// Decodes standard base64 (padding optional, whitespace ignored); nullopt on any other character or a size not
// accepted.
template <typename SizeOk>
std::optional<std::string> decodeBase64(std::string_view text, SizeOk sizeOk)
{
    if (!Crypto::init())
    {
        return std::nullopt;
    }

    std::string compact;

    for (char c : text)
    {
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '\v' && c != '\f')
        {
            compact += c;
        }
    }

    std::string out(compact.size(), '\0');
    for (int variant : { sodium_base64_VARIANT_ORIGINAL, sodium_base64_VARIANT_ORIGINAL_NO_PADDING })
    {
        std::size_t len = 0;
        const char* end = nullptr;
        if (sodium_base642bin(SodiumBytes::u(out), out.size(), compact.data(), compact.size(), nullptr, &len, &end,
                              variant) == 0 &&
            end == compact.data() + compact.size() && sizeOk(len))
        {
            out.resize(len);
            return out;
        }
    }

    return std::nullopt;
}

}

std::optional<std::string> Crypto::fromBase64(std::string_view text, std::size_t expectedSize)
{
    const auto sizeOk = [&](std::size_t n)
    {
        return n == expectedSize;
    };

    return decodeBase64(text, sizeOk);
}

std::optional<std::string> Crypto::fromBase64Up(std::string_view text, std::size_t maxSize)
{
    if (text.size() > maxSize * 2 + 16)
    {
        return std::nullopt; // far too long to decode to maxSize bytes
    }

    const auto sizeOk = [&](std::size_t n)
    {
        return n <= maxSize;
    };

    return decodeBase64(text, sizeOk);
}

std::string Crypto::randomBytes(std::size_t n)
{
    init();

    std::string out(n, '\0');

    randombytes_buf(out.data(), n);
    return out;
}

std::string Crypto::sha256(std::string_view data)
{
    init();

    std::string text(crypto_hash_sha256_BYTES, '\0');

    crypto_hash_sha256(SodiumBytes::u(text), SodiumBytes::u(data), data.size());
    return text;
}

std::string Crypto::hmacSha256(std::string_view data, std::string_view key)
{
    init();

    std::string text(crypto_auth_hmacsha256_BYTES, '\0');
    crypto_auth_hmacsha256_state st;

    crypto_auth_hmacsha256_init(&st, SodiumBytes::u(key), key.size());
    crypto_auth_hmacsha256_update(&st, SodiumBytes::u(data), data.size());
    crypto_auth_hmacsha256_final(&st, SodiumBytes::u(text));
    sodium_memzero(&st, sizeof st);
    return text;
}

std::string Crypto::agree(std::string_view mine, std::string_view theirs)
{
    init();

    unsigned char me[crypto_scalarmult_SCALARBYTES];
    unsigned char other[crypto_scalarmult_BYTES];
    std::string shared(crypto_box_BEFORENMBYTES, '\0');
    const bool ok = mine.size() == crypto_sign_SECRETKEYBYTES && theirs.size() == crypto_sign_PUBLICKEYBYTES &&
                    crypto_sign_ed25519_pk_to_curve25519(other, SodiumBytes::u(theirs)) == 0 &&
                    crypto_sign_ed25519_sk_to_curve25519(me, SodiumBytes::u(mine)) == 0 &&
                    crypto_box_beforenm(SodiumBytes::u(shared), other, me) == 0;

    sodium_memzero(me, sizeof me);
    return ok ? shared : std::string();
}

std::string Crypto::lock(std::string_view message, std::string_view key)
{
    if (!init() || key.size() != crypto_secretbox_KEYBYTES)
    {
        return {};
    }

    std::string box = hmacSha256(message, hmacSha256("nonce", key)).substr(0, crypto_secretbox_NONCEBYTES);

    box.resize(crypto_secretbox_NONCEBYTES + crypto_secretbox_MACBYTES + message.size());
    crypto_secretbox_easy(SodiumBytes::u(box) + crypto_secretbox_NONCEBYTES, SodiumBytes::u(message), message.size(),
                          SodiumBytes::u(std::string_view(box)), SodiumBytes::u(key));
    return box;
}

std::optional<std::string> Crypto::unlock(std::string_view box, std::string_view key)
{
    constexpr std::size_t kMore = crypto_secretbox_NONCEBYTES + crypto_secretbox_MACBYTES;

    if (!init() || key.size() != crypto_secretbox_KEYBYTES || box.size() < kMore)
    {
        return std::nullopt;
    }

    std::string message(box.size() - kMore, '\0');

    if (crypto_secretbox_open_easy(SodiumBytes::u(message), SodiumBytes::u(box.substr(crypto_secretbox_NONCEBYTES)),
                                   box.size() - crypto_secretbox_NONCEBYTES, SodiumBytes::u(box),
                                   SodiumBytes::u(key)) != 0)
    {
        return std::nullopt;
    }

    return message;
}

std::string Crypto::toHex(std::string_view raw)
{
    static const char digits[] = "0123456789abcdef";
    std::string out;

    out.reserve(raw.size() * 2);

    for (unsigned char c : raw)
    {
        out += digits[c >> 4];
        out += digits[c & 15];
    }

    return out;
}

std::string Crypto::sha256Hex(std::string_view data)
{
    return toHex(sha256(data));
}

Crypto::KeyPair::~KeyPair()
{
    sodium_memzero(secretKey.data(), secretKey.size());
}

} // namespace updraft::base
