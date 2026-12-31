#include "updraft/base/RegistryKey.h"

#include "updraft/base/Text.h"

namespace updraft::base
{

std::string RegistryKey::normal(std::string_view hive, std::string_view path)
{
    const std::string lower = Text::lower(hive);

    if (lower != "hklm" && lower != "hkcu" && lower != "hkcr")
    {
        return {};
    }

    std::string sub = Text::replaceAll(path, "/", "\\");

    while (!sub.empty() && sub.front() == '\\')
    {
        sub.erase(0, 1);
    }

    while (!sub.empty() && sub.back() == '\\')
    {
        sub.pop_back();
    }

    if (sub.find('\n') != std::string::npos || sub.find('\0') != std::string::npos ||
        sub.find("\\\\") != std::string::npos)
    {
        return {};
    }

    const std::string name = lower == "hklm" ? "HKLM" : lower == "hkcu" ? "HKCU" : "HKCR";

    return sub.empty() ? name : name + "\\" + sub;
}

} // namespace updraft::base
