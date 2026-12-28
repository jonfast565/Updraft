#include "ProxyAddress.h"

#include "updraft/base/Json.h"
#include "updraft/base/Url.h"

namespace updraft::settings
{

base::Json ProxyAddress::parts(const std::string& address)
{
    if (address.empty())
    {
        return {};
    }

    if (address == "none")
    {
        return base::Json().set("kind", "none");
    }

    const auto url = base::Url::parse(address);

    if (!url || url->host().empty())
    {
        return base::Json().set("kind", "http").set("host", ""); // it is wrong in the file: to be filled in again
    }

    base::Json json = base::Json().set("kind", url->scheme()).set("host", url->host());

    if (url->port() >= 0)
    {
        json.set("port", url->port());
    }

    const std::string& info = url->userInfo();
    const std::size_t colon = info.find(':');

    if (const std::string user = base::Url::percentDecode(info.substr(0, colon)); !user.empty())
    {
        json.set("user", user);
    }

    if (colon != std::string::npos)
    {
        json.set("password", base::Url::percentDecode(info.substr(colon + 1)));
    }

    return json;
}

std::string ProxyAddress::address(const base::Json& o)
{
    const std::string& kind = o["kind"].asString();
    const std::string& host = o["host"].asString();

    if (kind == "none")
    {
        return "none";
    }

    std::string who;

    if (o["user"].isString())
    {
        who = encoded(o["user"].asString()) +
              (o["password"].isString() ? ":" + encoded(o["password"].asString()) : "") + "@";
    }

    const std::string at = host.find(':') == std::string::npos || host.starts_with('[') ? host : "[" + host + "]";

    return kind + "://" + who + at + (o["port"].integer() ? ":" + std::to_string(*o["port"].integer()) : "");
}

std::string ProxyAddress::encoded(const std::string& s)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;

    for (const char ch : s)
    {
        const auto c = static_cast<unsigned char>(ch);
        const bool plain = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' ||
                           c == '.' || c == '_' || c == '~';
        if (plain)
        {
            out += ch;
        }
        else
        {
            (out += '%').append({ kHex[c >> 4], kHex[c & 15] });
        }
    }

    return out;
}

} // namespace updraft::settings
