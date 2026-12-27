#include "updraft/live/Parcel.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"

#include <algorithm>

namespace updraft::live
{

using base::Json;

namespace
{

class ParcelReader
{
public:
    static bool number(const Json& v, std::uint64_t* out)
    {
        if (v.isNull())
        {
            return true;
        }

        if (!v.integer() || *v.integer() < 0)
        {
            return false;
        }

        *out = std::uint64_t(*v.integer());
        return *out < (std::uint64_t(1) << 53);
    }

    static bool messages(const Json& v, Parcel* p)
    {
        if (v.isNull())
        {
            return true;
        }

        if (!v.isArray() || v.size() > Parcel::kMaxMessages)
        {
            return false;
        }

        p->carries = true;

        for (const Json& one : v.array())
        {
            if (!one.isString())
            {
                return false;
            }

            auto m = base::Crypto::fromBase64Up(one.asString(), Parcel::kMaxMessage);

            if (!m || m->empty())
            {
                return false;
            }

            p->messages.push_back(std::move(*m));
        }

        return true;
    }

    static bool word(const Json& v, std::string* out)
    {
        if (v.isNull())
        {
            return true;
        }

        *out = v.asString();
        return v.isString() && !out->empty() && out->size() <= 40 &&
               std::all_of(out->begin(), out->end(),
                           [](char c)
                           {
                               return (c >= 'a' && c <= 'z') || c == '-';
                           });
    }
};

} // namespace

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
