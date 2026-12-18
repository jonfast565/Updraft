#include "updraft/base/Crypto.h"

#include <sodium.h>

namespace updraft::base {

namespace {
const unsigned char *u(std::string_view s) { return reinterpret_cast<const unsigned char *>(s.data()); }
unsigned char *u(std::string &s) { return reinterpret_cast<unsigned char *>(s.data()); }
}

bool Crypto::init()
{
    static const bool ok = sodium_init() >= 0;
    return ok;
}

Crypto::KeyPair Crypto::generateKeyPair()
{
    init();
    KeyPair kp{std::string(crypto_sign_PUBLICKEYBYTES, '\0'), std::string(crypto_sign_SECRETKEYBYTES, '\0')};
    crypto_sign_keypair(u(kp.publicKey), u(kp.secretKey));
    return kp;
}

std::string Crypto::sign(std::string_view message, std::string_view secretKey)
{
    if (!init() || secretKey.size() != crypto_sign_SECRETKEYBYTES) return {};
    std::string sig(crypto_sign_BYTES, '\0');
    crypto_sign_detached(u(sig), nullptr, u(message), message.size(), u(secretKey));
    return sig;
}

bool Crypto::verify(std::string_view message, std::string_view signature, std::string_view publicKey)
{
    if (!init() || signature.size() != crypto_sign_BYTES || publicKey.size() != crypto_sign_PUBLICKEYBYTES) return false;
    return crypto_sign_verify_detached(u(signature), u(message), message.size(), u(publicKey)) == 0;
}

std::string Crypto::toBase64(std::string_view raw)
{
    init();
    std::string out(sodium_base64_encoded_len(raw.size(), sodium_base64_VARIANT_ORIGINAL), '\0');
    sodium_bin2base64(out.data(), out.size(), u(raw), raw.size(), sodium_base64_VARIANT_ORIGINAL);
    out.resize(out.size() - 1);   // the terminating NUL
    return out;
}

std::optional<std::string> Crypto::fromBase64(std::string_view text, std::size_t expectedSize)
{
    if (!init()) return std::nullopt;
    std::string compact;
    for (char c : text)
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '\v' && c != '\f') compact += c;
    std::string out(compact.size(), '\0');
    for (int variant : {sodium_base64_VARIANT_ORIGINAL, sodium_base64_VARIANT_ORIGINAL_NO_PADDING}) {
        std::size_t len = 0;
        const char *end = nullptr;
        if (sodium_base642bin(u(out), out.size(), compact.data(), compact.size(), nullptr, &len, &end, variant) == 0
            && end == compact.data() + compact.size() && len == expectedSize) {
            out.resize(len);
            return out;
        }
    }
    return std::nullopt;
}

std::string Crypto::sha256(std::string_view data)
{
    init();
    std::string h(crypto_hash_sha256_BYTES, '\0');
    crypto_hash_sha256(u(h), u(data), data.size());
    return h;
}

std::string Crypto::toHex(std::string_view raw)
{
    static const char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(raw.size() * 2);
    for (unsigned char c : raw) { out += digits[c >> 4]; out += digits[c & 15]; }
    return out;
}

std::string Crypto::sha256Hex(std::string_view data) { return toHex(sha256(data)); }

} // namespace updraft::base
