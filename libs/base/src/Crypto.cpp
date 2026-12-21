#include "updraft/base/Crypto.h"

#include <sodium.h>

#include <fstream>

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

namespace {
// Decodes standard base64 (padding optional, whitespace ignored); nullopt on any other character or a size not accepted.
template <typename SizeOk>
std::optional<std::string> decodeBase64(std::string_view text, SizeOk sizeOk)
{
    if (!Crypto::init()) return std::nullopt;
    std::string compact;
    for (char c : text)
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '\v' && c != '\f') compact += c;
    std::string out(compact.size(), '\0');
    for (int variant : {sodium_base64_VARIANT_ORIGINAL, sodium_base64_VARIANT_ORIGINAL_NO_PADDING}) {
        std::size_t len = 0;
        const char *end = nullptr;
        if (sodium_base642bin(u(out), out.size(), compact.data(), compact.size(), nullptr, &len, &end, variant) == 0
            && end == compact.data() + compact.size() && sizeOk(len)) {
            out.resize(len);
            return out;
        }
    }
    return std::nullopt;
}
} // namespace

std::optional<std::string> Crypto::fromBase64(std::string_view text, std::size_t expectedSize)
{
    return decodeBase64(text, [&](std::size_t n) { return n == expectedSize; });
}

std::optional<std::string> Crypto::fromBase64Up(std::string_view text, std::size_t maxSize)
{
    if (text.size() > maxSize * 2 + 16) return std::nullopt;   // far too long to decode to maxSize bytes
    return decodeBase64(text, [&](std::size_t n) { return n <= maxSize; });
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
    std::string h(crypto_hash_sha256_BYTES, '\0');
    crypto_hash_sha256(u(h), u(data), data.size());
    return h;
}

std::string Crypto::hmacSha256(std::string_view data, std::string_view key)
{
    init();
    std::string h(crypto_auth_hmacsha256_BYTES, '\0');
    crypto_auth_hmacsha256_state st;
    crypto_auth_hmacsha256_init(&st, u(key), key.size());
    crypto_auth_hmacsha256_update(&st, u(data), data.size());
    crypto_auth_hmacsha256_final(&st, u(h));
    sodium_memzero(&st, sizeof st);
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

struct Sha256::State {
    crypto_hash_sha256_state st;
};

Sha256::Sha256() : d(std::make_unique<State>())
{
    Crypto::init();
    crypto_hash_sha256_init(&d->st);
}

Sha256::~Sha256() = default;

void Sha256::add(std::string_view data) { crypto_hash_sha256_update(&d->st, u(data), data.size()); }

std::string Sha256::finish()
{
    std::string h(crypto_hash_sha256_BYTES, '\0');
    crypto_hash_sha256_final(&d->st, u(h));
    return h;
}

std::optional<std::string> Sha256::file(const std::string &path, std::int64_t *size)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) return std::nullopt;
    Sha256 h;
    std::string buf(1 << 20, '\0');
    std::int64_t total = 0;
    while (f) {
        f.read(buf.data(), std::streamsize(buf.size()));
        if (f.bad()) return std::nullopt;
        h.add(std::string_view(buf.data(), size_t(f.gcount())));
        total += f.gcount();
    }
    if (size) *size = total;
    return h.finish();
}

} // namespace updraft::base
