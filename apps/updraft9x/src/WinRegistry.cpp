#include "WinRegistry.h"

#include "Api.h"
#include "Key.h"
#include "NtSystem.h"
#include "SystemDll.h"

#include <algorithm>

namespace updraft::win9x
{

using legacy::RegValue;

namespace
{

constexpr DWORD kLongestName = 16384;
constexpr DWORD kLongestValue = 1024 * 1024;

}

unsigned long WinRegistry::more() const
{
    constexpr DWORD kWhole = 0x0100; // KEY_WOW64_64KEY: Windows before XP does not know it

    return m_whole && NtSystem::on64Bit() ? kWhole : 0;
}

std::optional<RegValue> WinRegistry::read(const std::string& path, const std::string& name) const
{
    const Key key(path, Key::Use::Look, more());
    DWORD type = 0;
    DWORD size = 0;

    if (!key || Api::get().query(key, name.c_str(), nullptr, &type, nullptr, &size) != ERROR_SUCCESS ||
        size > kLongestValue)
    {
        return std::nullopt;
    }

    RegValue value
    {
        type,
        std::string(size, '\0')
    };

    if (size > 0 && Api::get().query(key, name.c_str(), nullptr, &type, reinterpret_cast<BYTE*>(value.bytes.data()),
                                     &size) != ERROR_SUCCESS)
    {
        return std::nullopt;
    }

    value.type = type;
    value.bytes.resize(size);
    return value;
}

bool WinRegistry::write(const std::string& path, const std::string& name, const RegValue& v)
{
    const Key key(path, Key::Use::Make, more());

    return key && Api::get().set(key, name.c_str(), 0, v.type, reinterpret_cast<const BYTE*>(v.bytes.data()),
                                 DWORD(v.bytes.size())) == ERROR_SUCCESS;
}

bool WinRegistry::remove(const std::string& path, const std::string& name)
{
    const Key key(path, Key::Use::Change, more());

    return key && Api::get().deleteValue(key, name.c_str()) == ERROR_SUCCESS;
}

bool WinRegistry::exists(const std::string& path) const
{
    return bool(Key(path, Key::Use::Look, more()));
}

bool WinRegistry::create(const std::string& path)
{
    return bool(Key(path, Key::Use::Make, more()));
}

// Windows 95 would take all that is below with it.
bool WinRegistry::removeKey(const std::string& path)
{
    const std::size_t cut = path.rfind('\\');

    if (cut == std::string::npos || !names(path).empty() || !keys(path).empty())
    {
        return false;
    }

    const Key above(path.substr(0, cut), Key::Use::Change, more());

    return above && Api::get().deleteKey(above, path.substr(cut + 1).c_str()) == ERROR_SUCCESS;
}

std::vector<std::string> WinRegistry::names(const std::string& path) const
{
    std::vector<std::string> out;

    const Key key(path, Key::Use::Look, more());
    std::string name(kLongestName, '\0');
    for (DWORD i = 0; key; ++i)
    {
        DWORD size = kLongestName;

        if (Api::get().value(key, i, name.data(), &size, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
        {
            break;
        }

        out.emplace_back(name.data(), size);
    }

    // Windows 95 lists the default value also where none was ever set
    const auto matches = [&](const std::string& n)
    {
        return n.empty() && !read(path, n);
    };

    out.erase(std::remove_if(out.begin(), out.end(), matches), out.end());
    return out;
}

std::vector<std::string> WinRegistry::keys(const std::string& path) const
{
    std::vector<std::string> out;

    const Key key(path, Key::Use::Look, more());
    char name[512];
    for (DWORD i = 0; key; ++i)
    {
        DWORD size = sizeof name;

        if (Api::get().key(key, i, name, &size, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
        {
            break;
        }

        out.emplace_back(name, size);
    }

    return out;
}

} // namespace updraft::win9x
