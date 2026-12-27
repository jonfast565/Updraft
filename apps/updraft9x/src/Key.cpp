#include "Key.h"

#include "Api.h"

#include <algorithm>
#include <string>

namespace updraft::win9x
{

Key::Key(const std::string& path, Use use, DWORD more)
{
    const std::size_t cut = std::min(path.find('\\'), path.size());
    const std::string hive = path.substr(0, cut), sub = cut < path.size() ? path.substr(cut + 1) : std::string();
    const HKEY root = hive == "HKLM"   ? HKEY_LOCAL_MACHINE
                      : hive == "HKCU" ? HKEY_CURRENT_USER
                      : hive == "HKCR" ? HKEY_CLASSES_ROOT
                                       : nullptr;
    const Api& api = Api::get();

    if (!api || !root)
    {
        return;
    }

    const LONG e =
        use == Use::Make
            ? api.create(root, sub.c_str(), 0, nullptr, 0, KEY_READ | KEY_WRITE | more, nullptr, &m_key, nullptr)
            : api.open(root, sub.c_str(), 0, (use == Use::Look ? KEY_READ : KEY_READ | KEY_WRITE) | more, &m_key);
    if (e != ERROR_SUCCESS)
    {
        m_key = nullptr;
    }
}

} // namespace updraft::win9x
