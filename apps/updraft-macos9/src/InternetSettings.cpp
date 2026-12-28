#include "InternetSettings.h"

#include "InternetConfig.h"
#include "SharedLibrary.h"

#include <string>

namespace updraft::macos9
{

std::string InternetSettings::pascalText(const std::string& bytes, std::size_t at)
{
    return at < bytes.size() ? bytes.substr(at + 1, static_cast<unsigned char>(bytes[at])) : std::string();
}

legacy::ProxySettings InternetSettings::proxies()
{
    const InternetConfig ic;

    const std::string use = ic.value("UseHTTPProxy");
    if (use.empty() || !use[0])
    {
        return {};
    }

    legacy::ProxySettings found = legacy::ProxySettings::fromWindows(pascalText(ic.value("HTTPProxyHost"), 0), "");

    const std::string direct = ic.value("NoProxyDomains"); // a count, then so many Pascal strings
    const int count =
        direct.size() < 2 ? 0 : static_cast<unsigned char>(direct[0]) << 8 | static_cast<unsigned char>(direct[1]);
    std::size_t at = 2;
    for (int i = 0; i < count && at < direct.size(); ++i)
    {
        const std::string domain = pascalText(direct, at);

        at += domain.size() + 1;

        if (!domain.empty())
        {
            found.exceptions.push_back(domain[0] == '.' ? "*" + domain : domain);
        }
    }

    return found;
}

} // namespace updraft::macos9
