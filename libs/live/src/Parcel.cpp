#include "updraft/live/Parcel.h"

#include "ParcelReader.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"

namespace updraft::live
{

using base::Json;

bool Parcel::validLink(std::string_view link)
{
    return link.size() == 32 && link.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}

std::optional<Parcel> Parcel::parse(std::string_view text, std::string* err)
{
    const auto refuse = [err](const char* why)
    {
        if (err)
        {
            *err = why;
        }

        return std::nullopt;
    };

    if (text.size() > kMaxText)
    {
        return refuse("too long");
    }

    const auto parsed = Json::parse(text, err);

    if (!parsed)
    {
        return std::nullopt;
    }

    Parcel parcel;

    if (!parsed->isObject())
    {
        return refuse("expected an object");
    }

    if ((*parsed)["from"].isNull() && (*parsed)["ack"].isNull())
    {
        return refuse("neither from nor ack");
    }

    if (!ParcelReader::number((*parsed)["from"], &parcel.from) || !ParcelReader::number((*parsed)["ack"], &parcel.ack))
    {
        return refuse("bad numbers");
    }

    if (!ParcelReader::messages((*parsed)["m"], &parcel))
    {
        return refuse("bad messages");
    }

    if (!ParcelReader::word((*parsed)["over"], &parcel.over))
    {
        return refuse("bad over");
    }

    return parcel;
}

std::optional<Parcel> Parcel::unpack(std::string_view bytes)
{
    constexpr std::size_t kHead = 17;
    Parcel parcel;
    parcel.carries = true;

    const auto number = [&bytes](std::size_t size)
    {
        std::uint64_t n = 0;

        for (const char c : bytes.substr(0, size))
        {
            n = n << 8 | static_cast<unsigned char>(c);
        }

        bytes.remove_prefix(size);
        return n;
    };

    if (bytes.size() < kHead)
    {
        return std::nullopt;
    }

    parcel.from = number(8);
    parcel.ack = number(8);

    const std::size_t word = std::size_t(number(1));

    // as large as JSON may have them
    if (((parcel.from | parcel.ack) >> 53) != 0 || word > bytes.size())
    {
        return std::nullopt;
    }

    if (word > 0 && !ParcelReader::word(Json(std::string(bytes.substr(0, word))), &parcel.over))
    {
        return std::nullopt;
    }

    bytes.remove_prefix(word);

    while (!bytes.empty())
    {
        const std::uint64_t size = bytes.size() < 4 ? kMaxMessage + 1 : number(4);

        if (size > kMaxMessage || size > bytes.size() || parcel.messages.size() == kMaxMessages)
        {
            return std::nullopt;
        }

        parcel.messages.emplace_back(bytes.substr(0, std::size_t(size)));
        bytes.remove_prefix(std::size_t(size));
    }

    return parcel;
}

std::string Parcel::pack() const
{
    std::string out;
    std::size_t all = 17 + over.size();

    for (const std::string& one : messages)
    {
        all += 4 + one.size();
    }

    out.reserve(all);

    const auto number = [&out](std::uint64_t n, int size)
    {
        while (--size >= 0)
        {
            out += char(n >> (8 * size));
        }
    };

    number(from, 8);
    number(ack, 8);
    number(over.size(), 1);
    out += over;

    for (const std::string& one : messages)
    {
        number(one.size(), 4);
        out += one;
    }

    return out;
}

std::string Parcel::dump() const
{
    Json object = Json::Object{};

    object.set("from", std::int64_t(from)).set("ack", std::int64_t(ack));

    if (carries)
    {
        Json array = Json::Array{};

        for (const std::string& one : messages)
        {
            array.push(base::Crypto::toBase64(one));
        }

        object.set("m", std::move(array));
    }

    if (!over.empty())
    {
        object.set("over", over);
    }

    return object.dump();
}

} // namespace updraft::live
