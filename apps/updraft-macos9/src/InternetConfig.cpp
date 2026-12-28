#include "InternetConfig.h"

#include "SharedLibrary.h"

#include <algorithm>
#include <string>

namespace updraft::macos9
{

InternetConfig::InternetConfig()
{
    const SharedLibrary library("InternetConfigLib");
    const bool found = library.find("ICStart", start) && library.find("ICStop", stop) && library.find("ICGetPref", get);
    if (!found || start(&m_instance, 'UpDr') != noErr)
    {
        m_instance = nullptr;
    }
}

std::string InternetConfig::value(const char* key) const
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

} // namespace updraft::macos9
