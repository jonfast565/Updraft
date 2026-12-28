#include "updraft/base/Origin.h"

#include "updraft/base/Base64Url.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Url.h"

namespace updraft::base
{

std::string Origin::of(std::string_view url)
{
    const auto parsedUrl = Url::parse(url);

    if (!parsedUrl || !parsedUrl->hasAuthority() || parsedUrl->effectivePort() <= 0)
    {
        return {};
    }

    std::string host = parsedUrl->host();

    if (host.ends_with('.'))
    {
        host.pop_back();
    }

    return host.empty() ? std::string()
                        : parsedUrl->scheme() + "://" + host + ":" + std::to_string(parsedUrl->effectivePort());
}

std::string Origin::digest(std::string_view url)
{
    const std::string one = of(url);

    return one.empty() ? std::string() : Base64Url::encode(Crypto::sha256(one));
}

std::string Origin::tag(std::string_view url)
{
    const std::string one = of(url);

    return one.empty() ? std::string() : Crypto::sha256Hex(one).substr(0, 32);
}

} // namespace updraft::base
