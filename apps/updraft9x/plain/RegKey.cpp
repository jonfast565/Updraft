#include "RegKey.h"

#include "Calls.h"
#include "SystemDll.h"

#include <vector>

namespace updraft::plain_setup
{

RegKey::RegKey(HKEY root, const std::string& path, REGSAM access, Way way)
{
    const DWORD none = REG_OPTION_NON_VOLATILE;

    const auto all = [&](const wchar_t* p)
    {
        return RegOpenKeyExW(root, p, 0, access, &m_key);
    };

    const auto for95 = [&](const char* p)
    {
        return RegOpenKeyExA(root, p, 0, access, &m_key);
    };

    const auto l1 = [&](const wchar_t* p)
    {
        return RegCreateKeyExW(root, p, 0, nullptr, none, access, nullptr, &m_key, nullptr);
    };

    const auto l2 = [&](const char* p)
    {
        return RegCreateKeyExA(root, p, 0, nullptr, none, access, nullptr, &m_key, nullptr);
    };

    const LONG code = way == Way::Open ? Calls::one(all, for95, path) : Calls::one(l1, l2, path);
    if (code != ERROR_SUCCESS)
    {
        m_key = nullptr;
    }
}

RegKey::~RegKey()
{
    if (m_key)
    {
        RegCloseKey(m_key);
    }
}

std::string RegKey::text(const std::string& name, DWORD* type) const
{
    DWORD kind = 0;
    DWORD size = 0;

    if (!m_key)
    {
        return {};
    }

    if (Calls::isNt())
    {
        const std::wstring wide = Calls::wide(name);

        RegQueryValueExW(m_key, wide.c_str(), nullptr, &kind, nullptr, &size);

        std::vector<wchar_t> out(size / 2 + 2, L'\0');

        size = DWORD(out.size() - 1) * 2;

        const LONG code =
            RegQueryValueExW(m_key, wide.c_str(), nullptr, &kind, reinterpret_cast<BYTE*>(out.data()), &size);

        if (type)
        {
            *type = kind;
        }

        return code == ERROR_SUCCESS && (kind == REG_SZ || kind == REG_EXPAND_SZ) ? Calls::utf8(out.data())
                                                                                  : std::string();
    }

    std::vector<char> out(4096, '\0');

    size = DWORD(out.size() - 1);

    const LONG code =
        RegQueryValueExA(m_key, Calls::ansi(name).c_str(), nullptr, &kind, reinterpret_cast<BYTE*>(out.data()), &size);

    if (type)
    {
        *type = kind;
    }

    return code == ERROR_SUCCESS && kind == REG_SZ ? Calls::fromAnsi(out.data()) : std::string();
}

bool RegKey::write(const std::string& name, const std::string& text, DWORD type) const
{
    if (!m_key)
    {
        return false;
    }

    if (Calls::isNt())
    {
        const std::wstring wide = Calls::wide(text);

        return RegSetValueExW(m_key, Calls::wide(name).c_str(), 0, type, reinterpret_cast<const BYTE*>(wide.c_str()),
                              DWORD(wide.size() + 1) * 2) == ERROR_SUCCESS;
    }

    const std::string ansi = Calls::ansi(text);

    return RegSetValueExA(m_key, Calls::ansi(name).c_str(), 0, type, reinterpret_cast<const BYTE*>(ansi.c_str()),
                          DWORD(ansi.size() + 1)) == ERROR_SUCCESS;
}

bool RegKey::write(const std::string& name, DWORD number) const
{
    return m_key && RegSetValueExA(m_key, Calls::ansi(name).c_str(), 0, REG_DWORD,
                                   reinterpret_cast<const BYTE*>(&number), sizeof number) == ERROR_SUCCESS;
}

bool RegKey::remove(HKEY root, const std::string& path, REGSAM view)
{
    using DeleteIn = LONG WINAPI(HKEY, const wchar_t*, REGSAM, DWORD);

    // Only this one reaches the part for 64-bit programs
    if (const auto in = win9x::SystemDll::find<DeleteIn>("advapi32.dll", "RegDeleteKeyExW"); in && view != 0)
    {
        return in(root, Calls::wide(path).c_str(), view, 0) == ERROR_SUCCESS;
    }

    return Calls::isNt() ? RegDeleteKeyW(root, Calls::wide(path).c_str()) == ERROR_SUCCESS
                         : RegDeleteKeyA(root, Calls::ansi(path).c_str()) == ERROR_SUCCESS;
}

} // namespace updraft::plain_setup
