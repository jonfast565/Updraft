#include "updraft/model/SoftwareIcon.h"

#include "updraft/base/Crypto.h"
#include "updraft/model/KeyFingerprint.h"

namespace updraft
{

namespace
{

constexpr std::string_view kPngStart("\x89PNG\r\n\x1a\n\0\0\0\rIHDR", 16);
constexpr std::string_view kPngEnd("\0\0\0\0IEND\xae\x42\x60\x82", 12);
constexpr std::size_t kHash = 64;

}

std::uint32_t SoftwareIcon::number(std::string_view b, std::size_t at)
{
    std::uint32_t n = 0;

    for (std::size_t i = 0; i < 4; ++i)
    {
        n = n << 8 | static_cast<unsigned char>(b[at + i]);
    }

    return n;
}

std::string SoftwareIcon::place(const std::string& hash, bool plain)
{
    return std::string(kFolder) + "/" + hash + (plain ? ".raw" : ".png");
}

bool SoftwareIcon::isPlace(std::string_view name)
{
    return name.size() == kHash + 4 && (name.substr(kHash) == ".png" || name.substr(kHash) == ".raw") &&
           KeyFingerprint::valid(std::string(name.substr(0, kHash)));
}

std::string SoftwareIcon::problem(std::string_view bytes, bool plain)
{
    if (plain)
    {
        return bytes.size() == kPlainBytes ? std::string()
                                           : "a plain icon has " + std::to_string(kPlainBytes) + " bytes";
    }

    if (bytes.size() > kMaxPng)
    {
        return "an icon can have " + std::to_string(kMaxPng / 1024) + " KiB";
    }

    if (bytes.size() < kPngStart.size() + 17 + kPngEnd.size() || bytes.substr(0, kPngStart.size()) != kPngStart)
    {
        return "it is not a PNG picture";
    }

    if (bytes.substr(bytes.size() - kPngEnd.size()) != kPngEnd)
    {
        return "it is not complete";
    }

    const std::uint32_t wide = number(bytes, 16);
    const std::uint32_t high = number(bytes, 20);
    if (wide != high || wide < std::uint32_t(kMinSide) || wide > std::uint32_t(kMaxSide))
    {
        return "an icon is square, " + std::to_string(kMinSide) + " to " + std::to_string(kMaxSide) + " pixels wide";
    }

    return {};
}

bool SoftwareIcon::is(std::string_view bytes, std::string_view hash, bool plain)
{
    return problem(bytes, plain).empty() && base::Crypto::sha256Hex(bytes) == hash;
}

SoftwareIcon::Pixel SoftwareIcon::at(std::string_view plain, int side, int x, int y)
{
    if (plain.size() != kPlainBytes || (side != kLarge && side != kSmall) || x < 0 || y < 0 || x >= side || y >= side)
    {
        return {};
    }

    const std::size_t from =
        (side == kSmall ? std::size_t(4) * kLarge * kLarge : 0) + std::size_t(4) * std::size_t(y * side + x);

    const auto one = [&](std::size_t i)
    {
        return static_cast<std::uint8_t>(plain[from + i]);
    };

    return { one(0), one(1), one(2), one(3) };
}

} // namespace updraft
