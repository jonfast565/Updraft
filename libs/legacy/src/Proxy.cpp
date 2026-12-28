#include "updraft/legacy/Proxy.h"

#include "Entry.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/legacy/Address.h"

#include <cstdlib>

namespace updraft::legacy
{

using base::Url;

std::optional<Proxy> Proxy::parse(std::string_view text, std::string* why)
{
    if (text == "none")
    {
        return Proxy{};
    }

    const auto url = Url::parse(text);

    if (url && url->scheme() == "socks5")
    {
        *why = "proxy: SOCKS cannot be used here, only http://server:port";

        return std::nullopt;
    }

    auto p = url && url->scheme() == "http" ? Entry::read(url->host()) : std::nullopt;
    const std::string info = url ? url->userInfo() : std::string();
    const std::size_t colon = info.find(':');
    if (p)
    {
        p->port = url->port() > 0 ? url->port() : 3128;
        p->user = Url::percentDecode(info.substr(0, colon));

        if (colon != std::string::npos)
        {
            p->password = Url::percentDecode(info.substr(colon + 1));
        }

        return p;
    }

    *why = "proxy must look like http://server:port";

    return std::nullopt;
}

std::string Proxy::authorization() const
{
    return user.empty() ? std::string() : "Basic " + base::Crypto::toBase64(user + ":" + password);
}

} // namespace updraft::legacy
