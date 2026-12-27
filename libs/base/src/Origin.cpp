#include "updraft/base/Origin.h"

#include "updraft/base/Base64Url.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Url.h"

namespace updraft::base
{

std::string Origin::of(std::string_view url)
{
    const auto u = Url::parse(url);

    if (!u || !u->hasAuthority() || u->effectivePort() <= 0)
    {
        return {};
    }

    std::string host = u->host();

    if (host.ends_with('.'))
    {
        host.pop_back();
    }

    return host.empty() ? std::string() : u->scheme() + "://" + host + ":" + std::to_string(u->effectivePort());
}

std::string Origin::digest(std::string_view url)
{
    const std::string o = of(url);
    return o.empty() ? std::string() : Base64Url::encode(Crypto::sha256(o));
}

std::string Origin::tag(std::string_view url)
{
    const std::string o = of(url);
    return o.empty() ? std::string() : Crypto::sha256Hex(o).substr(0, 32);
}

} // namespace updraft::base
