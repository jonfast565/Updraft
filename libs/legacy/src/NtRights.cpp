#include "updraft/legacy/NtRights.h"

#include "Ace.h"

#include <optional>
#include <vector>

namespace updraft::legacy
{

namespace
{

using Bytes = std::string_view;
constexpr Bytes kSystem("\1\1\0\0\0\0\0\5\x12\0\0\0", 12);
constexpr Bytes kWorld("\1\1\0\0\0\0\0\1\0\0\0\0", 12);
constexpr Bytes kAdmins("\1\2\0\0\0\0\0\5\x20\0\0\0\x20\2\0\0", 16);
constexpr Bytes kUsers("\1\2\0\0\0\0\0\5\x20\0\0\0\x21\2\0\0", 16);
constexpr std::uint32_t kAll = 0x1F01FF;
constexpr std::uint32_t kReadAndRun = 0x1200A9;
constexpr std::uint32_t kReadData = 1;
constexpr std::uint32_t kGenericRead = 0x80000000;
constexpr std::uint32_t kGenericAll = 0x10000000;
constexpr std::size_t kHead = 20;
constexpr std::size_t kListHead = 8;
constexpr std::uint16_t kListThere = 0x0004;
constexpr std::uint16_t kShut = 0x1000;
constexpr std::uint16_t kInOnePiece = 0x8000;

std::optional<std::uint32_t> number(Bytes b, std::size_t at, int bytes)
{
    if (at > b.size() || b.size() - at < std::size_t(bytes))
    {
        return std::nullopt;
    }

    std::uint32_t n = 0;

    for (int i = bytes; i > 0; --i)
    {
        n = n << 8 | static_cast<unsigned char>(b[at + std::size_t(i) - 1]);
    }

    return n;
}

// nullopt: it can't be read, or everybody may do everything.
std::optional<std::vector<Ace>> listOf(Bytes d)
{
    const auto flags = number(d, 2, 2);
    const auto at = number(d, 16, 4);

    if (!flags || !at || !(*flags & kListThere) || !(*flags & kInOnePiece) || *at < kHead)
    {
        return std::nullopt;
    }

    const auto count = number(d, std::size_t(*at) + 4, 2);

    if (!count)
    {
        return std::nullopt;
    }

    std::vector<Ace> all;

    std::size_t next = std::size_t(*at) + kListHead;
    for (std::uint32_t i = 0; i < *count; ++i)
    {
        const auto type = number(d, next, 1);
        const auto flag = number(d, next + 1, 1);
        const auto size = number(d, next + 2, 2);
        const auto mask = number(d, next + 4, 4);

        if (!type || !flag || !size || !mask || *size <= Ace::kAceHead || d.size() - next < *size)
        {
            return std::nullopt;
        }

        all.push_back({ int(*type), int(*flag), *mask, d.substr(next + Ace::kAceHead, *size - Ace::kAceHead) });
        next += *size;
    }

    return all;
}

}

std::string NtRights::make(Readers who, bool shut)
{
    std::string entries = Ace::allow(kSystem, kAll) + Ace::allow(kAdmins, kAll);

    if (who != Readers::Admins)
    {
        entries += Ace::allow(kUsers, kReadAndRun);
    }

    const std::uint32_t count = who != Readers::Admins ? 3 : 2;
    const std::string list = Ace::little(2, 2) + Ace::little(std::uint32_t(kListHead + entries.size()), 2) +
                             Ace::little(count, 2) + Ace::little(0, 2) + entries;
    const auto flags = std::uint32_t(kInOnePiece | kListThere | (shut ? kShut : 0));

    return Ace::little(1, 2) + Ace::little(flags, 2) + Ace::little(0, 4) + Ace::little(0, 4) + Ace::little(0, 4) +
           Ace::little(kHead, 4) + list;
}

bool NtRights::fits(Readers who, Bytes descriptor)
{
    if (who == Readers::AsItIs)
    {
        return true;
    }

    const auto all = listOf(descriptor);

    if (!all)
    {
        return false;
    }

    bool read = false;

    for (const Ace& a : *all)
    {
        if (a.flags & Ace::kOnlyBelow)
        {
            continue;
        }

        const bool users = a.who == kUsers || a.who == kWorld;

        if (a.type == Ace::kDenied && who == Readers::Everyone && users)
        {
            return false;
        }

        if (a.type == Ace::kDenied)
        {
            continue;
        }

        if (who == Readers::Admins && (a.type != Ace::kAllowed || (a.who != kSystem && a.who != kAdmins)))
        {
            return false;
        }

        read = read || (a.type == Ace::kAllowed && users && (a.mask & (kReadData | kGenericRead | kGenericAll)));
    }

    return who == Readers::Admins || read;
}

bool NtRights::hasOwner(Bytes descriptor)
{
    return number(descriptor, 4, 4).value_or(0) != 0;
}

} // namespace updraft::legacy
