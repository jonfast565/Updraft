#include "updraft/fleet/Wake.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;

namespace
{

bool refuse(std::string* why, const char* text)
{
    if (why)
    {
        *why = text;
    }

    return false;
}

int hexDigit(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

} // namespace

bool Wake::validMac(std::string_view mac)
{
    if (mac.size() != 17)
    {
        return false;
    }

    for (std::size_t i = 0; i < mac.size(); ++i)
    {
        if (i % 3 == 2 ? mac[i] != ':' : hexDigit(mac[i]) < 0)
        {
            return false;
        }
    }

    const bool group = hexDigit(mac[1]) & 1;
    return !group && mac != "00:00:00:00:00:00" &&
           mac != "02:00:00:00:00:00"; // the second is what systems say instead of a real one
}

bool Wake::validNetwork(std::string_view name)
{
    const auto plain = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
               c == '-';
    };

    return !name.empty() && name.size() <= 40 && std::all_of(name.begin(), name.end(), plain);
}

bool Wake::read(const Json& o, Wake* out, std::string* why)
{
    if (!o.isObject() || o.object().size() != 1 || !o["macs"].isArray())
    {
        return refuse(why, "wake must be {\"macs\": [...]} and nothing else");
    }

    Wake w;

    for (const Json& m : o["macs"].array())
    {
        if (!m.isString() || !validMac(m.asString()))
        {
            return refuse(why, "wake.macs: each must be a hardware address like 0a:1b:2c:3d:4e:5f");
        }

        if (std::find(w.macs.begin(), w.macs.end(), m.asString()) != w.macs.end())
        {
            return refuse(why, "wake.macs: each address once");
        }

        w.macs.push_back(m.asString());
    }

    if (w.macs.empty() || w.macs.size() > kMaxAddresses)
    {
        return refuse(why, "wake.macs needs 1 to 50 hardware addresses");
    }

    *out = std::move(w);
    return true;
}

Json Wake::toJson(const Wake& w)
{
    Json macs = Json::Array{};

    for (const std::string& m : w.macs)
    {
        macs.push(m);
    }

    return Json().set("macs", std::move(macs));
}

} // namespace updraft::fleet
