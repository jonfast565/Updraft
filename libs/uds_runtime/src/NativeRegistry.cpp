#include "NativeRegistry.h"

#include "JournaledFile.h"
#include "LaunchServices.h"
#include "Platform.h"
#include "Reg.h"
#include "SystemCommand.h"
#include "WindowsShell.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>
#include <windows.h>

namespace updraft::uds
{

bool NativeRegistry::splitKey(const std::string& full, HKEY* root, std::string* sub)
{
    const std::size_t slash = full.find('\\');
    const std::string hive = base::Text::lower(full.substr(0, slash));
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

DWORD NativeRegistry::typeOf(const std::string& t)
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

std::string NativeRegistry::nameOf(DWORD t)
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

std::string NativeRegistry::decode(DWORD type, const std::vector<char>& raw)
{
    const auto* wide = reinterpret_cast<const wchar_t*>(raw.data());
    const std::size_t units = raw.size() / 2;
    switch (type)
    {
    case REG_DWORD:
    {
        std::uint32_t value = 0;

        if (raw.size() < 4)
        {
            return {};
        }

        std::memcpy(&value, raw.data(), 4);
        return std::to_string(value);
    }
    case REG_QWORD:
    {
        std::uint64_t value = 0;

        if (raw.size() < 8)
        {
            return {};
        }

        std::memcpy(&value, raw.data(), 8);
        return std::to_string(value);
    }
    default:
        return base::Crypto::toBase64(std::string_view(raw.data(), raw.size()));
    case REG_MULTI_SZ:
    {
        std::string text = utf8(wide, units);

        for (int i = 0; i < 2 && text.ends_with('\0'); ++i)
        {
            text.pop_back(); // the end of the last text, and the list's
        }

        std::replace(text.begin(), text.end(), '\0', '\n');
        return text;
    }
    case REG_SZ:
    case REG_EXPAND_SZ:
    {
        std::size_t length = 0;

        while (length < units && wide[length] != 0)
        {
            ++length;
        }

        return utf8(wide, length);
    }
    }
}

std::vector<char> NativeRegistry::encode(const std::string& type, const std::string& data)
{
    std::vector<char> out;

    const auto bytes = [&out](const void* p, std::size_t n)
    {
        out.insert(out.end(), static_cast<const char*>(p), static_cast<const char*>(p) + n);
    };

    if (type == "dword")
    {
        const auto value = number<std::uint32_t>(data);

        bytes(&value, 4);
    }
    else if (type == "qword")
    {
        const auto value = number<std::uint64_t>(data);

        bytes(&value, 8);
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
        std::u16string wide = base::Text::toUtf16(data);

        if (type == "multi")
        {
            std::replace(wide.begin(), wide.end(), u'\n', char16_t(0));
            wide += char16_t(0);
        }

        wide += char16_t(0);
        bytes(wide.data(), wide.size() * 2);
    }

    return out;
}

bool NativeRegistry::get(const std::string& key, const std::string& name, RegValue* out)
{
    HKEY root;
    HKEY otherKey;

    std::string sub;
    if (!splitKey(key, &root, &sub) ||
        RegOpenKeyExW(root, w(sub).c_str(), 0, KEY_READ | view(), &otherKey) != ERROR_SUCCESS)
    {
        return false;
    }

    DWORD type = 0;
    DWORD size = 0;
    bool ok = RegQueryValueExW(otherKey, w(name).c_str(), nullptr, &type, nullptr, &size) == ERROR_SUCCESS;

    if (ok)
    {
        std::vector<char> buf(size);

        ok = RegQueryValueExW(otherKey, w(name).c_str(), nullptr, &type, reinterpret_cast<LPBYTE>(buf.data()), &size) ==
             ERROR_SUCCESS;
        buf.resize(size);

        if (ok && out)
        {
            *out = { nameOf(type), decode(type, buf) };
        }
    }

    RegCloseKey(otherKey);
    return ok;
}

bool NativeRegistry::set(const std::string& key, const std::string& name, const RegValue& v, std::string* err)
{
    HKEY root;
    HKEY otherKey;

    std::string sub;
    if (!splitKey(key, &root, &sub) || RegCreateKeyExW(root, w(sub).c_str(), 0, nullptr, 0, KEY_SET_VALUE | view(),
                                                       nullptr, &otherKey, nullptr) != ERROR_SUCCESS)
    {
        if (err)
        {
            *err = "cannot open " + key + " for writing (administrator rights needed for HKLM)";
        }

        return false;
    }

    const std::vector<char> data = encode(v.type, v.data);
    const LONG rc = RegSetValueExW(otherKey, w(name).c_str(), 0, typeOf(v.type),
                                   reinterpret_cast<const BYTE*>(data.data()), DWORD(data.size()));

    RegCloseKey(otherKey);

    if (rc != ERROR_SUCCESS && err)
    {
        *err = "cannot write " + key + "\\" + name + " (error " + std::to_string(rc) + ")";
    }

    return rc == ERROR_SUCCESS;
}

bool NativeRegistry::removeValue(const std::string& key, const std::string& name, std::string* err)
{
    HKEY root;
    HKEY otherKey;

    std::string sub;
    if (!splitKey(key, &root, &sub) ||
        RegOpenKeyExW(root, w(sub).c_str(), 0, KEY_SET_VALUE | view(), &otherKey) != ERROR_SUCCESS)
    {
        return true; // already gone
    }

    const LONG rc = RegDeleteValueW(otherKey, w(name).c_str());

    RegCloseKey(otherKey);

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

bool NativeRegistry::keyExists(const std::string& key)
{
    HKEY root;
    HKEY otherKey;

    std::string sub;
    if (!splitKey(key, &root, &sub) ||
        RegOpenKeyExW(root, w(sub).c_str(), 0, KEY_READ | view(), &otherKey) != ERROR_SUCCESS)
    {
        return false;
    }

    RegCloseKey(otherKey);
    return true;
}

bool NativeRegistry::removeTree(const std::string& key, std::string* err)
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

bool NativeRegistry::restoreKey(const std::string& name, const std::map<std::string, RegValue>& values,
                                std::string* err)
{
    HKEY root;
    HKEY key;
    std::string sub;
    if (values.empty() && splitKey(name, &root, &sub) &&
        RegCreateKeyExW(root, w(sub).c_str(), 0, nullptr, 0, KEY_READ | view(), nullptr, &key, nullptr) ==
            ERROR_SUCCESS)
    {
        RegCloseKey(key);
    }

    for (const auto& [valueName, value] : values)
    {
        if (!set(name, valueName, value, err))
        {
            return false;
        }
    }

    return true;
}

bool NativeRegistry::restoreTree(const RegTree& tree, std::string* err)
{
    for (const auto& [name, values] : tree)
    {
        if (!restoreKey(name, values, err))
        {
            return false;
        }
    }

    return true;
}

bool NativeRegistry::removeKeyIfEmpty(const std::string& key)
{
    HKEY root;
    std::string sub;

    if (!splitKey(key, &root, &sub) || sub.empty())
    {
        return false;
    }

    HKEY otherKey;
    DWORD keys = 1;
    DWORD values = 1;

    if (RegOpenKeyExW(root, w(sub).c_str(), 0, KEY_READ | view(), &otherKey) != ERROR_SUCCESS)
    {
        return false;
    }

    const bool told = RegQueryInfoKeyW(otherKey, nullptr, nullptr, nullptr, &keys, nullptr, nullptr, &values, nullptr,
                                       nullptr, nullptr, nullptr) == ERROR_SUCCESS;

    RegCloseKey(otherKey);

    // Windows itself would delete one that still has values.
    return told && keys == 0 && values == 0 && RegDeleteKeyExW(root, w(sub).c_str(), view(), 0) == ERROR_SUCCESS;
}

void NativeRegistry::collect(const std::string& key, RegTree* out)
{
    HKEY root;
    HKEY otherKey;

    std::string sub;
    if (!splitKey(key, &root, &sub) ||
        RegOpenKeyExW(root, w(sub).c_str(), 0, KEY_READ | view(), &otherKey) != ERROR_SUCCESS)
    {
        return;
    }

    auto& vals = (*out)[Registry::fold(key)];
    std::vector<wchar_t> name(16384);

    for (DWORD i = 0;; ++i)
    {
        DWORD nl = DWORD(name.size());

        DWORD type = 0;
        DWORD size = 0;
        if (RegEnumValueW(otherKey, i, name.data(), &nl, nullptr, &type, nullptr, &size) != ERROR_SUCCESS)
        {
            break;
        }

        const std::string text = utf8(name.data(), nl);
        RegValue value;
        if (get(key, text, &value))
        {
            vals[Registry::fold(text)] = value;
        }
    }

    std::vector<std::string> subs;

    for (DWORD i = 0;; ++i)
    {
        DWORD nl = DWORD(name.size());

        if (RegEnumKeyExW(otherKey, i, name.data(), &nl, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
        {
            break;
        }

        subs.push_back(utf8(name.data(), nl));
    }

    RegCloseKey(otherKey);

    for (const std::string& s : subs)
    {
        collect(key + '\\' + s, out);
    }
}

} // namespace updraft::uds
