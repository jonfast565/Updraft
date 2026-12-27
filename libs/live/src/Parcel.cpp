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

    const auto o = Json::parse(text, err);

    if (!o)
    {
        return std::nullopt;
    }

    Parcel p;

    if (!o->isObject())
    {
        return refuse("expected an object");
    }

    if ((*o)["from"].isNull() && (*o)["ack"].isNull())
    {
        return refuse("neither from nor ack");
    }

    if (!ParcelReader::number((*o)["from"], &p.from) || !ParcelReader::number((*o)["ack"], &p.ack))
    {
        return refuse("bad numbers");
    }

    if (!ParcelReader::messages((*o)["m"], &p))
    {
        return refuse("bad messages");
    }

    if (!ParcelReader::word((*o)["over"], &p.over))
    {
        return refuse("bad over");
    }

    return p;
}

std::string Parcel::dump() const
{
    Json o = Json::Object{};
    o.set("from", std::int64_t(from)).set("ack", std::int64_t(ack));

    if (carries)
    {
        Json m = Json::Array{};

        for (const std::string& one : messages)
        {
            m.push(base::Crypto::toBase64(one));
        }

        o.set("m", std::move(m));
    }

    if (!over.empty())
    {
        o.set("over", over);
    }

    return o.dump();
}

} // namespace updraft::live
