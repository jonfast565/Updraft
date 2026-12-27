#include "updraft/fleet/Fetch.h"

#include "CommandField.h"
#include "updraft/base/Url.h"

#include <algorithm>
#include <cctype>

namespace updraft::fleet
{

bool Fetch::validName(std::string_view name)
{
    const auto ok = [](char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '+' || c == '-';
    };

    return !name.empty() && name.size() <= 255 && name.front() != '.' && std::all_of(name.begin(), name.end(), ok);
}

// The manifest's rule for pinned downloads: https, or plain http to a mirror on this machine; a host, no credentials.
bool Fetch::validUrl(std::string_view url)
{
    if (url.size() > 2048 || !CommandField::line(url, 2048))
    {
        return false;
    }

    const auto u = base::Url::parse(url);

    if (!u || u->host().empty() || !u->userInfo().empty() || u->hasFragment())
    {
        return false;
    }

    const bool loopback =
        u->scheme() == "http" && (u->host() == "127.0.0.1" || u->host() == "localhost" || u->host() == "[::1]");
    return u->scheme() == "https" || loopback;
}

} // namespace updraft::fleet
