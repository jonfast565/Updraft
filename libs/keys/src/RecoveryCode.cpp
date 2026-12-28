#include "updraft/keys/RecoveryCode.h"

#include "BackupKeys.h"
#include "updraft/base/Crypto.h"

#include <cctype>

namespace updraft::keys
{

using base::Crypto;

namespace
{

constexpr std::string_view kLetters = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"; // Crockford's base 32
constexpr std::size_t kSecret = 32;
constexpr std::size_t kCheck = 4;

}

std::string RecoveryCode::checkOf(const std::string& secret)
{
    const std::string hash = Crypto::sha256("updraft recovery check|" + secret);
    std::string out;

    for (std::size_t i = 0; i < kCheck; ++i)
    {
        out += kLetters[static_cast<unsigned char>(hash[i]) % 32];
    }

    return out;
}

std::string RecoveryCode::make()
{
    std::string secret;

    for (const unsigned char c : Crypto::randomBytes(kSecret))
    {
        secret += kLetters[c % 32];
    }

    return *read(secret + checkOf(secret));
}

std::optional<std::string> RecoveryCode::read(std::string_view typed)
{
    std::string plain;

    for (const char c : typed)
    {
        if (c == '-' || std::isspace(static_cast<unsigned char>(c)))
        {
            continue;
        }

        char u = char(std::toupper(static_cast<unsigned char>(c)));
        u = u == 'O' ? '0' : u == 'I' || u == 'L' ? '1' : u;

        if (kLetters.find(u) == std::string_view::npos)
        {
            return std::nullopt;
        }

        plain += u;
    }

    if (plain.size() != kSecret + kCheck || checkOf(plain.substr(0, kSecret)) != plain.substr(kSecret))
    {
        return std::nullopt;
    }

    std::string out;

    for (std::size_t i = 0; i < plain.size(); ++i)
    {
        out += (i && i % 4 == 0 ? "-" : "") + std::string(1, plain[i]);
    }

    return out;
}

std::string RecoveryCode::publicKey(const std::string& code)
{
    const auto keys = BackupKeys::keysOf(code);

    return keys ? Crypto::toBase64(keys->publicKey) : std::string();
}

} // namespace updraft::keys
