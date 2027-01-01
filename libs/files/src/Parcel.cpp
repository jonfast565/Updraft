#include "updraft/files/Parcel.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"

#include <algorithm>
#include <array>

namespace updraft::files
{

using base::Crypto;
using base::Json;

namespace
{

constexpr std::size_t kLength = 8;
constexpr std::uint64_t kMost = std::uint64_t(1) << 50;
constexpr std::array<const char*, 7> kCodes{ "", "failed", "gone", "permission", "special", "link", "in-use" };

} // namespace

std::string Parcel::number(std::uint64_t n)
{
    std::string out(kLength, '\0');

    for (std::size_t i = kLength; i-- > 0; n >>= 8)
    {
        out[i] = char(n & 0xff);
    }

    return out;
}

Parcel::Parcel(std::vector<Item> items, std::string list)
    : m_items(std::move(items)),
      m_list(std::move(list))
{
    std::uint64_t at = m_list.size();

    m_starts.reserve(m_items.size() + 1);

    for (const Item& item : m_items)
    {
        m_starts.push_back(at);
        at += item.folder ? 0 : item.size + 1;
    }

    m_starts.push_back(at);
}

Parcel Parcel::pack(std::vector<Item> items)
{
    Json list = Json::Array{};

    for (const Item& item : items)
    {
        Json one = Json::Array{};

        one.push(item.path);
        one.push(item.folder ? std::int64_t(-1) : std::int64_t(item.size));
        one.push(item.changed);
        list.push(std::move(one));
    }

    const std::string text = list.dump();

    return { std::move(items), number(text.size()) + text };
}

std::optional<Parcel> Parcel::unpack(std::string_view begin, std::string* why)
{
    why->clear();

    if (begin.size() < kLength)
    {
        return std::nullopt;
    }

    std::uint64_t length = 0;

    for (std::size_t i = 0; i < kLength; ++i)
    {
        length = length << 8 | std::uint8_t(begin[i]);
    }

    if (length > kMaxList)
    {
        *why = "protocol";

        return std::nullopt;
    }

    if (begin.size() < kLength + length)
    {
        return std::nullopt;
    }

    const auto json = Json::parse(begin.substr(kLength, length));
    std::vector<Item> items;
    std::uint64_t all = 0;

    *why = json && json->isArray() && json->size() > 0 && json->size() <= Item::kMost ? "" : "protocol";

    for (const Json& one : why->empty() ? json->array() : Json::Array{})
    {
        const auto size = one[1].integer();
        const auto changed = one[2].integer();
        Item item;

        if (!one.isArray() || one.size() != 3 || !one[0].isString() || !size || *size < -1 || !changed)
        {
            *why = "protocol";

            return std::nullopt;
        }

        item.path = one[0].asString();
        item.folder = *size < 0;
        item.size = item.folder ? 0 : std::uint64_t(*size);
        item.changed = *changed;
        all += item.size;

        if (!item.valid() || all > kMost)
        {
            *why = "protocol";

            return std::nullopt;
        }

        items.push_back(std::move(item));
    }

    if (!why->empty())
    {
        return std::nullopt;
    }

    return Parcel(std::move(items), std::string(begin.substr(0, kLength + length)));
}

Parcel::Spot Parcel::spot(std::uint64_t plain) const
{
    if (plain < m_list.size())
    {
        return { true, 0, 0 };
    }

    // folders take no room: the last that begins there is the one
    const auto after = std::ranges::upper_bound(m_starts, plain);
    const std::size_t item = std::size_t(after - m_starts.begin()) - 1;

    return { false, item, plain - m_starts[item] };
}

std::uint64_t Parcel::lockedOf(std::uint64_t plain)
{
    return plain + (plain + kPlain - 1) / kPlain * (kLocked - kPlain);
}

bool Parcel::possible(std::uint64_t locked)
{
    const std::uint64_t last = locked % kLocked;

    return locked > kLocked - kPlain && locked < kMost && (last == 0 || last > kLocked - kPlain);
}

std::string Parcel::chunkKey(std::uint64_t chunk, std::uint64_t locked, std::string_view key)
{
    return Crypto::hmacSha256("parcel" + number(chunk) + number(locked), key);
}

std::string Parcel::lock(std::string_view plain, std::uint64_t chunk, std::uint64_t locked, std::string_view key)
{
    return Crypto::lock(plain, chunkKey(chunk, locked, key));
}

std::optional<std::string> Parcel::unlock(std::string_view box, std::uint64_t chunk, std::uint64_t locked,
                                          std::string_view key)
{
    const std::uint64_t at = chunk * kLocked;
    if (at >= locked || box.size() != std::min<std::uint64_t>(kLocked, locked - at))
    {
        return std::nullopt;
    }

    return Crypto::unlock(box, chunkKey(chunk, locked, key));
}

char Parcel::mark(const std::string& code)
{
    const auto it = std::ranges::find(kCodes, code);

    return char(it == kCodes.end() ? 1 : it - kCodes.begin());
}

std::string Parcel::codeOf(char mark)
{
    const auto at = std::size_t(std::uint8_t(mark));

    return at < kCodes.size() ? kCodes[at] : "failed";
}

} // namespace updraft::files
