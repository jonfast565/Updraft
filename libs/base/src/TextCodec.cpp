#include "updraft/base/TextCodec.h"

#include <cstdint>

namespace updraft::base
{

namespace
{

constexpr std::string_view kUrl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
constexpr std::string_view k32 = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

// Bytes regrouped into `bits`-wide digits of `alphabet`, the last one padded with zero bits.
std::string encodeBits(std::string_view raw, int bits, std::string_view alphabet)
{
    std::string out;
    std::uint32_t acc = 0;
    int have = 0;

    for (const unsigned char c : raw)
    {
        acc = (acc << 8) | c;

        for (have += 8; have >= bits; have -= bits)
        {
            out += alphabet[(acc >> (have - bits)) & ((1u << bits) - 1)];
        }

        acc &= (1u << have) - 1;
    }

    if (have > 0)
    {
        out += alphabet[(acc << (bits - have)) & ((1u << bits) - 1)];
    }

    return out;
}

// Adds one digit; false once bits are left over that no encoder writes.
class BitReader
{
public:
    explicit BitReader(int bits)
        : m_bits(bits)
    {}

    void add(std::uint32_t digit)
    {
        m_acc = (m_acc << m_bits) | digit;
        m_have += m_bits;

        if (m_have < 8)
        {
            return;
        }

        m_have -= 8;
        m_out += char((m_acc >> m_have) & 0xff);
        m_acc &= (1u << m_have) - 1;
    }

    bool clean() const { return m_have < m_bits && m_acc == 0; }

    std::string take() { return std::move(m_out); }

private:
    int m_bits, m_have = 0;
    std::uint32_t m_acc = 0;
    std::string m_out;
};

} // namespace

std::string Base64Url::encode(std::string_view raw)
{
    return encodeBits(raw, 6, kUrl);
}

std::optional<std::string> Base64Url::decode(std::string_view text, std::size_t maxSize)
{
    if (text.size() > maxSize / 3 * 4 + 4)
    {
        return std::nullopt;
    }

    BitReader r(6);

    for (const char c : text)
    {
        const std::size_t at = kUrl.find(c);

        if (at == std::string_view::npos)
        {
            return std::nullopt;
        }

        r.add(std::uint32_t(at));
    }

    if (!r.clean())
    {
        return std::nullopt;
    }

    std::string out = r.take();

    if (out.size() > maxSize)
    {
        return std::nullopt;
    }

    return out;
}

std::string Base32::encode(std::string_view raw)
{
    return encodeBits(raw, 5, k32);
}

std::optional<std::string> Base32::decode(std::string_view text)
{
    BitReader r(5);

    for (char c : text)
    {
        if (c == ' ' || c == '-')
        {
            continue;
        }

        if (c >= 'a' && c <= 'z')
        {
            c = char(c - 'a' + 'A');
        }

        const std::size_t at = k32.find(c);

        if (at == std::string_view::npos)
        {
            return std::nullopt;
        }

        r.add(std::uint32_t(at));
    }

    if (!r.clean())
    {
        return std::nullopt;
    }

    return r.take();
}

} // namespace updraft::base
