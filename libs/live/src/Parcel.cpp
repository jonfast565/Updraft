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
