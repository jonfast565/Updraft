#include "updraft/base/Totp.h"

#include "updraft/base/Base32.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/LegacyDigest.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Url.h"

namespace updraft::base
{

std::string Totp::newSecret()
{
    return Crypto::randomBytes(20);
}

std::string Totp::hmacSha1(std::string_view key, std::string_view message)
{
    std::string text = key.size() > 64 ? LegacyDigest::sha1(key) : std::string(key);

    text.resize(64, '\0');

    std::string inner = text;
    std::string outer = text;

    for (char& c : inner)
    {
        c = char(c ^ 0x36);
    }

    for (char& c : outer)
    {
        c = char(c ^ 0x5c);
    }

    return LegacyDigest::sha1(outer + LegacyDigest::sha1(inner + std::string(message)));
}

std::string Totp::code(std::string_view secret, std::int64_t step, int digits)
{
    std::string counter(8, '\0');

    for (int i = 0; i < 8; ++i)
    {
        counter[std::size_t(7 - i)] = char((std::uint64_t(step) >> (8 * i)) & 0xff);
    }

    const std::string text = hmacSha1(secret, counter);
    const std::size_t at = static_cast<unsigned char>(text[19]) & 0x0f;
    std::uint32_t n = 0;

    for (std::size_t i = 0; i < 4; ++i)
    {
        n = (n << 8) | static_cast<unsigned char>(text[at + i]);
    }

    n &= 0x7fffffff;

    std::string out(std::size_t(digits), '0');

    for (int i = digits - 1; i >= 0; --i, n /= 10)
    {
        out[std::size_t(i)] = char('0' + n % 10);
    }

    return out;
}

std::optional<std::int64_t> Totp::match(std::string_view secret, std::string_view typed, std::int64_t unixSeconds,
                                        std::int64_t lastUsed)
{
    std::optional<std::int64_t> found;

    const std::int64_t now = stepAt(unixSeconds);
    for (std::int64_t step = now - 1; step <= now + 1; ++step)
    {
        if (Secret::equal(code(secret, step), typed) && step > lastUsed && !found)
        {
            found = step;
        }
    }

    return found;
}

std::string Totp::uri(std::string_view secret, std::string_view issuer, std::string_view account)
{
    const std::string percentEncode = Url::percentEncode(issuer);

    return "otpauth://totp/" + percentEncode + ":" + Url::percentEncode(account) + "?secret=" + Base32::encode(secret) +
           "&issuer=" + percentEncode + "&algorithm=SHA1&digits=6&period=30";
}

} // namespace updraft::base
