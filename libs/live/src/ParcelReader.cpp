#include "ParcelReader.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/live/Parcel.h"

#include <algorithm>

namespace updraft::live
{

bool ParcelReader::number(const base::Json& v, std::uint64_t* out)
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

bool ParcelReader::messages(const base::Json& v, Parcel* p)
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

    for (const base::Json& one : v.array())
    {
        if (!one.isString())
        {
            return false;
        }

        auto base64Up = base::Crypto::fromBase64Up(one.asString(), Parcel::kMaxMessage);

        if (!base64Up || base64Up->empty())
        {
            return false;
        }

        p->messages.push_back(std::move(*base64Up));
    }

    return true;
}

bool ParcelReader::word(const base::Json& v, std::string* out)
{
    if (v.isNull())
    {
        return true;
    }

    *out = v.asString();

    const auto matches = [](char c)
    {
        return (c >= 'a' && c <= 'z') || c == '-';
    };

    return v.isString() && !out->empty() && out->size() <= 40 && std::all_of(out->begin(), out->end(), matches);
}

} // namespace updraft::live
