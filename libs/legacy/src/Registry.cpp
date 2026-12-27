#include "updraft/legacy/Registry.h"

#include "updraft/base/Text.h"

namespace updraft::legacy
{

using base::Text;

std::string Registry::key(std::string_view hive, std::string_view path)
{
    const std::string h = Text::lower(hive);

    if (h != "hklm" && h != "hkcu" && h != "hkcr")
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

    const std::string name = h == "hklm" ? "HKLM" : h == "hkcu" ? "HKCU" : "HKCR";
    return sub.empty() ? name : name + "\\" + sub;
}

} // namespace updraft::legacy
