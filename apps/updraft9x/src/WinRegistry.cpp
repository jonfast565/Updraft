#include "WinComputer.h"

#include "SystemDll.h"

#include <algorithm>

namespace updraft::win9x
{

using legacy::RegValue;

namespace
{

constexpr DWORD kLongestName = 16384, kLongestValue = 1024 * 1024;

// The registry's functions, looked up once.
class Api
{
public:
    static const Api& get()
    {
        static const Api api;
        return api;
    }

    explicit operator bool() const { return m_ok; }

    decltype(::RegOpenKeyExA)* open = nullptr;
    decltype(::RegCreateKeyExA)* create = nullptr;
    decltype(::RegCloseKey)* close = nullptr;
    decltype(::RegQueryValueExA)* query = nullptr;
    decltype(::RegSetValueExA)* set = nullptr;
    decltype(::RegDeleteValueA)* deleteValue = nullptr;
    decltype(::RegDeleteKeyA)* deleteKey = nullptr;
    decltype(::RegEnumValueA)* value = nullptr;
    decltype(::RegEnumKeyExA)* key = nullptr;

private:
    Api()
    {
        const char* dll = "advapi32.dll";
        m_ok = SystemDll::find(open, dll, "RegOpenKeyExA") && SystemDll::find(create, dll, "RegCreateKeyExA") &&
               SystemDll::find(close, dll, "RegCloseKey") && SystemDll::find(query, dll, "RegQueryValueExA") &&
               SystemDll::find(set, dll, "RegSetValueExA") && SystemDll::find(deleteValue, dll, "RegDeleteValueA") &&
               SystemDll::find(deleteKey, dll, "RegDeleteKeyA") && SystemDll::find(value, dll, "RegEnumValueA") &&
               SystemDll::find(key, dll, "RegEnumKeyExA");
    }

    bool m_ok = false;
};

// One key, open.
class Key
{
public:
    enum class Use
    {
        Look,
        Change,
        Make
    };

    Key(const std::string& path, Use use, DWORD more)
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

    ~Key()
    {
        if (m_key)
        {
            Api::get().close(m_key);
        }
    }

    Key(const Key&) = delete;
    Key& operator=(const Key&) = delete;

    explicit operator bool() const { return m_key != nullptr; }

    operator HKEY() const { return m_key; }

private:
    HKEY m_key = nullptr;
};

} // namespace

unsigned long WinRegistry::more() const
{
    constexpr DWORD kWhole = 0x0100; // KEY_WOW64_64KEY: Windows before XP does not know it
    return m_whole && NtSystem::on64Bit() ? kWhole : 0;
}

std::optional<RegValue> WinRegistry::read(const std::string& path, const std::string& name) const
{
    const Key key(path, Key::Use::Look, more());
    DWORD type = 0, size = 0;

    if (!key || Api::get().query(key, name.c_str(), nullptr, &type, nullptr, &size) != ERROR_SUCCESS ||
        size > kLongestValue)
    {
        return std::nullopt;
    }

    RegValue v
    {
        type,
        std::string(size, '\0')
    };

    if (size > 0 && Api::get().query(key, name.c_str(), nullptr, &type, reinterpret_cast<BYTE*>(v.bytes.data()),
                                     &size) != ERROR_SUCCESS)
    {
        return std::nullopt;
    }

    v.type = type;
    v.bytes.resize(size);
    return v;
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
    out.erase(std::remove_if(out.begin(), out.end(),
                             [&](const std::string& n)
                             {
                                 return n.empty() && !read(path, n);
                             }),
              out.end());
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
