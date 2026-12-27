// Native Windows registry backend. Compiled only with -DUPDRAFT_WINDOWS_SUPPORT=ON on Windows (see CMakeLists).
// Not verified on Windows since its move to std C++.
#include "Platform.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"

#include <charconv>
#include <cstdint>
#include <cstring>
#include <vector>

#include <windows.h>

namespace updraft::uds
{

using base::Text;

namespace
{

bool splitKey(const std::string& full, HKEY* root, std::string* sub)
{
    const std::size_t slash = full.find('\\');
    const std::string hive = Text::lower(full.substr(0, slash));
    *sub = slash == std::string::npos ? std::string() : full.substr(slash + 1);

    if (hive == "hklm")
    {
        *root = HKEY_LOCAL_MACHINE;
    }
    else if (hive == "hkcu")
    {
        *root = HKEY_CURRENT_USER;
    }
    else if (hive == "hkcr")
    {
        *root = HKEY_CLASSES_ROOT;
    }
    else
    {
        return false;
    }

    return true;
}

// wchar_t is UTF-16 on Windows
std::wstring w(const std::string& s)
{
    const std::u16string u = Text::toUtf16(s);
    return std::wstring(u.begin(), u.end());
}

std::string utf8(const wchar_t* p, std::size_t n)
{
    return Text::fromUtf16(std::u16string(p, p + n));
}

REGSAM view()
{
    return KEY_WOW64_64KEY;
}

template <typename T>
T number(const std::string& s)
{
    T v = 0;
    std::from_chars(s.data(), s.data() + s.size(), v); // toUInt / toULongLong: 0 when not a number
    return v;
}

DWORD typeOf(const std::string& t)
{
    if (t == "expand")
    {
        return REG_EXPAND_SZ;
    }

    if (t == "dword")
    {
        return REG_DWORD;
    }

    if (t == "qword")
    {
        return REG_QWORD;
    }

    if (t == "multi")
    {
        return REG_MULTI_SZ;
    }

    if (t == "bin")
    {
        return REG_BINARY;
    }

    if (t.starts_with("type"))
    {
        return number<DWORD>(t.substr(4));
    }

    return REG_SZ;
}

std::string nameOf(DWORD t)
{
    switch (t)
    {
    case REG_EXPAND_SZ:
        return "expand";
    case REG_DWORD:
        return "dword";
    case REG_QWORD:
        return "qword";
    case REG_MULTI_SZ:
        return "multi";
    case REG_BINARY:
        return "bin";
    case REG_SZ:
        return "sz";
    default:
        return "type" + std::to_string(t); // as it is, in Base64
    }
}

std::string decode(DWORD type, const std::vector<char>& raw)
{
    const auto* wide = reinterpret_cast<const wchar_t*>(raw.data());
    const std::size_t units = raw.size() / 2;
    switch (type)
    {
    case REG_DWORD:
    {
        std::uint32_t v = 0;

        if (raw.size() < 4)
        {
            return {};
        }

        std::memcpy(&v, raw.data(), 4);
        return std::to_string(v);
    }
    case REG_QWORD:
    {
        std::uint64_t v = 0;

        if (raw.size() < 8)
        {
            return {};
        }

        std::memcpy(&v, raw.data(), 8);
        return std::to_string(v);
    }
    default:
        return base::Crypto::toBase64(std::string_view(raw.data(), raw.size()));
    case REG_MULTI_SZ:
    {
        std::string s = utf8(wide, units);

        for (int i = 0; i < 2 && s.ends_with('\0'); ++i)
        {
            s.pop_back(); // the end of the last text, and the list's
        }

        for (char& c : s)
        {
            if (c == '\0')
            {
                c = '\n';
            }
        }

        return s;
    }
    case REG_SZ:
    case REG_EXPAND_SZ:
    {
        std::size_t n = 0;

        while (n < units && wide[n] != 0)
        {
            ++n;
        }

        return utf8(wide, n);
    }
    }
}

std::vector<char> encode(const std::string& type, const std::string& data)
{
    std::vector<char> out;
    const auto bytes = [&out](const void* p, std::size_t n)
    {
        out.insert(out.end(), static_cast<const char*>(p), static_cast<const char*>(p) + n);
    };

    if (type == "dword")
    {
        const auto v = number<std::uint32_t>(data);
        bytes(&v, 4);
    }
    else if (type == "qword")
    {
        const auto v = number<std::uint64_t>(data);
        bytes(&v, 8);
    }
    else if (type == "bin" || type.starts_with("type"))
    {
        const auto raw = base::Crypto::fromBase64Up(data, 1u << 24);
        if (raw)
        {
            bytes(raw->data(), raw->size());
        }
    }
    else
    {
        std::u16string s = Text::toUtf16(data);

        if (type == "multi")
        {
            for (char16_t& c : s)
            {
                if (c == u'\n')
                {
                    c = 0;
                }
            }

            s += char16_t(0);
        }

        s += char16_t(0);
        bytes(s.data(), s.size() * 2);
    }

    return out;
}

class NativeRegistry : public RegistryStore
{
public:
    bool get(const std::string& key, const std::string& name, RegValue* out) override
    {
        HKEY root, h;

        std::string sub;
        if (!splitKey(key, &root, &sub) ||
            RegOpenKeyExW(root, w(sub).c_str(), 0, KEY_READ | view(), &h) != ERROR_SUCCESS)
        {
            return false;
        }

        DWORD type = 0, size = 0;
        bool ok = RegQueryValueExW(h, w(name).c_str(), nullptr, &type, nullptr, &size) == ERROR_SUCCESS;

        if (ok)
        {
            std::vector<char> buf(size);
            ok = RegQueryValueExW(h, w(name).c_str(), nullptr, &type, reinterpret_cast<LPBYTE>(buf.data()), &size) ==
                 ERROR_SUCCESS;
            buf.resize(size);

            if (ok && out)
            {
                *out = { nameOf(type), decode(type, buf) };
            }
        }

        RegCloseKey(h);
        return ok;
    }

    bool set(const std::string& key, const std::string& name, const RegValue& v, std::string* err) override
    {
        HKEY root, h;

        std::string sub;
        if (!splitKey(key, &root, &sub) || RegCreateKeyExW(root, w(sub).c_str(), 0, nullptr, 0, KEY_SET_VALUE | view(),
                                                           nullptr, &h, nullptr) != ERROR_SUCCESS)
        {
            if (err)
            {
                *err = "cannot open " + key + " for writing (administrator rights needed for HKLM)";
            }

            return false;
        }

        const std::vector<char> data = encode(v.type, v.data);
        const LONG rc = RegSetValueExW(h, w(name).c_str(), 0, typeOf(v.type),
                                       reinterpret_cast<const BYTE*>(data.data()), DWORD(data.size()));
        RegCloseKey(h);

        if (rc != ERROR_SUCCESS && err)
        {
            *err = "cannot write " + key + "\\" + name + " (error " + std::to_string(rc) + ")";
        }

        return rc == ERROR_SUCCESS;
    }

    bool removeValue(const std::string& key, const std::string& name, std::string* err) override
    {
        HKEY root, h;

        std::string sub;
        if (!splitKey(key, &root, &sub) ||
            RegOpenKeyExW(root, w(sub).c_str(), 0, KEY_SET_VALUE | view(), &h) != ERROR_SUCCESS)
        {
            return true; // already gone
        }

        const LONG rc = RegDeleteValueW(h, w(name).c_str());
        RegCloseKey(h);

        if (rc != ERROR_SUCCESS && rc != ERROR_FILE_NOT_FOUND)
        {
            if (err)
            {
                *err = "cannot delete " + key + "\\" + name;
            }

            return false;
        }

        return true;
    }

    bool keyExists(const std::string& key) override
    {
        HKEY root, h;

        std::string sub;
        if (!splitKey(key, &root, &sub) ||
            RegOpenKeyExW(root, w(sub).c_str(), 0, KEY_READ | view(), &h) != ERROR_SUCCESS)
        {
            return false;
        }

        RegCloseKey(h);
        return true;
    }

    RegTree snapshot(const std::string& key) override
    {
        RegTree out;
        collect(key, &out);
        return out;
    }

    bool removeTree(const std::string& key, std::string* err) override
    {
        HKEY root;
        std::string sub;

        if (!splitKey(key, &root, &sub) || sub.empty())
        {
            if (err)
            {
                *err = "refusing to delete " + key;
            }

            return false;
        }

        const LONG rc = RegDeleteTreeW(root, w(sub).c_str());
        if (rc != ERROR_SUCCESS && rc != ERROR_FILE_NOT_FOUND)
        {
            if (err)
            {
                *err = "cannot delete key " + key + " (error " + std::to_string(rc) + ")";
            }

            return false;
        }

        RegDeleteKeyW(root, w(sub).c_str());
        return true;
    }

    bool restoreTree(const RegTree& tree, std::string* err) override
    {
        for (const auto& [k, vals] : tree)
        {
            if (vals.empty())
            {
                HKEY r, h;
                std::string s;
                if (splitKey(k, &r, &s) && RegCreateKeyExW(r, w(s).c_str(), 0, nullptr, 0, KEY_READ | view(), nullptr,
                                                           &h, nullptr) == ERROR_SUCCESS)
                {
                    RegCloseKey(h);
                }
            }

            for (const auto& [name, v] : vals)
            {
                if (!set(k, name, v, err))
                {
                    return false;
                }
            }
        }

        return true;
    }

    bool removeKeyIfEmpty(const std::string& key) override
    {
        HKEY root;
        std::string sub;

        if (!splitKey(key, &root, &sub) || sub.empty())
        {
            return false;
        }

        HKEY h;
        DWORD keys = 1, values = 1;

        if (RegOpenKeyExW(root, w(sub).c_str(), 0, KEY_READ | view(), &h) != ERROR_SUCCESS)
        {
            return false;
        }

        const bool told = RegQueryInfoKeyW(h, nullptr, nullptr, nullptr, &keys, nullptr, nullptr, &values, nullptr,
                                           nullptr, nullptr, nullptr) == ERROR_SUCCESS;
        RegCloseKey(h);
        // Windows itself would delete one that still has values.
        return told && keys == 0 && values == 0 && RegDeleteKeyExW(root, w(sub).c_str(), view(), 0) == ERROR_SUCCESS;
    }

private:
    void collect(const std::string& key, RegTree* out)
    {
        HKEY root, h;

        std::string sub;
        if (!splitKey(key, &root, &sub) ||
            RegOpenKeyExW(root, w(sub).c_str(), 0, KEY_READ | view(), &h) != ERROR_SUCCESS)
        {
            return;
        }

        auto& vals = (*out)[Registry::fold(key)];
        std::vector<wchar_t> name(16384);

        for (DWORD i = 0;; ++i)
        {
            DWORD nl = DWORD(name.size()), type = 0, size = 0;

            if (RegEnumValueW(h, i, name.data(), &nl, nullptr, &type, nullptr, &size) != ERROR_SUCCESS)
            {
                break;
            }

            const std::string n = utf8(name.data(), nl);
            RegValue v;
            if (get(key, n, &v))
            {
                vals[Registry::fold(n)] = v;
            }
        }

        std::vector<std::string> subs;

        for (DWORD i = 0;; ++i)
        {
            DWORD nl = DWORD(name.size());

            if (RegEnumKeyExW(h, i, name.data(), &nl, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
            {
                break;
            }

            subs.push_back(utf8(name.data(), nl));
        }

        RegCloseKey(h);

        for (const std::string& s : subs)
        {
            collect(key + '\\' + s, out);
        }
    }
};

} // namespace

std::unique_ptr<RegistryStore> openNativeRegistry(std::string*)
{
    return std::make_unique<NativeRegistry>();
}

} // namespace updraft::uds
