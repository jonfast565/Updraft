#include "InternetSettings.h"

#include "SharedLibrary.h"

#include <algorithm>
#include <string>

namespace updraft::macos9
{

namespace
{

// Internet Config, from its programmer's documentation; Retro68 has no header for it.
class InternetConfig
{
public:
    InternetConfig()
    {
        const SharedLibrary library("InternetConfigLib");
        const bool found =
            library.find("ICStart", start) && library.find("ICStop", stop) && library.find("ICGetPref", get);
        if (!found || start(&m_instance, 'UpDr') != noErr)
        {
            m_instance = nullptr;
        }
    }

    ~InternetConfig()
    {
        if (m_instance)
        {
            stop(m_instance);
        }
    }

    InternetConfig(const InternetConfig&) = delete;
    InternetConfig& operator=(const InternetConfig&) = delete;

    std::string value(const char* key) const // as the bytes are; "" = not set
    {
        if (!m_instance)
        {
            return {};
        }

        Str255 name;
        MacFile::pstring(key, name);
        char bytes[2048];
        long size = sizeof bytes;

        unsigned long attributes = 0;
        if (get(m_instance, name, &attributes, bytes, &size) != noErr)
        {
            return {};
        }

        return std::string(bytes, std::size_t(std::clamp<long>(size, 0, sizeof bytes)));
    }

private:
    pascal long (*start)(void** instance, OSType creator) = nullptr;
    pascal long (*stop)(void* instance) = nullptr;
    pascal long (*get)(void* instance, const unsigned char* key, unsigned long* attributes, void* to,
                       long* size) = nullptr;
    void* m_instance = nullptr;
};

std::string pascalText(const std::string& bytes, std::size_t at)
{
    return at < bytes.size() ? bytes.substr(at + 1, static_cast<unsigned char>(bytes[at])) : std::string();
}

} // namespace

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
