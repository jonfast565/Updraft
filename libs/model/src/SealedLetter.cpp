#include "updraft/model/SealedLetter.h"

#include "updraft/base/Crypto.h"

#include <cstdint>
#include <utility>

namespace updraft
{

using base::Crypto;

namespace
{

constexpr std::string_view kMark = "L1";
constexpr std::size_t kTag = 4;

}

std::string SealedLetter::textKey(std::string_view key, std::string_view about)
{
    return Crypto::hmacSha256("updraft letter 1: text " + Crypto::sha256(about), key);
}

std::string SealedLetter::tag(std::string_view oneTime, std::string_view reader)
{
    return Crypto::hmacSha256(reader, oneTime).substr(0, kTag);
}

std::string SealedLetter::slotKey(std::string_view shared, std::string_view oneTime, std::string_view reader)
{
    return Crypto::hmacSha256("updraft letter 1: reader " + std::string(oneTime) + std::string(reader), shared);
}

std::string SealedLetter::seedFor(std::string_view mySecret, std::string_view about, std::string_view text)
{
    return Crypto::hmacSha256("updraft letter 1: seed " + Crypto::sha256(about) + Crypto::sha256(text), mySecret);
}

SealedLetter::Seed SealedLetter::workedOut(std::string mySecret)
{
    return [secret = std::move(mySecret)](std::string_view about, std::string_view text)
    {
        return seedFor(secret, about, text);
    };
}

std::string SealedLetter::seal(const std::vector<std::string>& readers, std::string_view about, std::string_view text,
                               std::string_view seed)
{
    if (readers.empty() || readers.size() > kMaxReaders || seed.size() != kSeedBytes)
    {
        return {};
    }

    const Crypto::KeyPair oneTime = Crypto::keyPairFrom(Crypto::hmacSha256("updraft letter 1: one-time key", seed));
    const std::string key = Crypto::hmacSha256("updraft letter 1: key", seed);
    std::string out(kMark);
    out += char(readers.size() >> 8);
    out += char(readers.size() & 0xFF);
    out += oneTime.publicKey;

    for (const std::string& r : readers)
    {
        const std::string shared = Crypto::agree(oneTime.secretKey, r);

        if (shared.empty())
        {
            return {};
        }

        out += tag(oneTime.publicKey, r) + Crypto::lock(key, slotKey(shared, oneTime.publicKey, r));
    }

    return out + Crypto::lock(text, textKey(key, about));
}

std::size_t SealedLetter::readers(std::string_view letter)
{
    if (letter.size() < kHeadBytes || !letter.starts_with(kMark))
    {
        return 0;
    }

    const std::size_t n = (std::size_t(std::uint8_t(letter[2])) << 8) | std::uint8_t(letter[3]);

    return n <= kMaxReaders && letter.size() >= overhead(n) ? n : 0;
}

SealedLetter::Opened SealedLetter::open(std::string_view mySecret, std::string_view about, std::string_view letter)
{
    Opened out;
    const std::size_t n = readers(letter);

    if (n == 0 || mySecret.size() != Crypto::kSecretKeyBytes)
    {
        return out;
    }

    const std::string_view me = mySecret.substr(Crypto::kSecretKeyBytes - Crypto::kPublicKeyBytes);
    const std::string_view oneTime = letter.substr(4, Crypto::kPublicKeyBytes);
    const std::string mine = tag(oneTime, me);
    for (std::size_t i = 0; i < n; ++i)
    {
        const std::string_view slot = letter.substr(kHeadBytes + i * kSlotBytes, kSlotBytes);

        if (slot.substr(0, kTag) != mine)
        {
            continue;
        }

        out.mine = true;

        const std::string shared = Crypto::agree(mySecret, oneTime);
        const auto key =
            shared.empty() ? std::nullopt : Crypto::unlock(slot.substr(kTag), slotKey(shared, oneTime, me));
        if (key)
        {
            out.text = Crypto::unlock(letter.substr(kHeadBytes + n * kSlotBytes), textKey(*key, about));
        }

        if (out.text)
        {
            return out;
        }
    }

    return out;
}

} // namespace updraft
