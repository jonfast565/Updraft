// +--------------------------------------------------------------------------------------------------+
// | File:        NativeRegistry.h                                                                    |
// | Description: Windows: reads and writes the system's own registry, in its 64-bit view.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"
#include "updraft/uds/RegistryStore.h"

#include <charconv>
#include <cstring>
#include <map>
#include <vector>
#include <windows.h>
#include <cstddef>

namespace updraft::uds
{

class NativeRegistry : public RegistryStore
{
    static bool splitKey(const std::string& full, HKEY* root, std::string* sub);

    // wchar_t is UTF-16 on Windows
    static std::wstring w(const std::string& s)
    {
        const std::u16string wide = base::Text::toUtf16(s);

        return std::wstring(wide.begin(), wide.end());
    }

    static std::string utf8(const wchar_t* p, std::size_t n) { return base::Text::fromUtf16(std::u16string(p, p + n)); }

    static REGSAM view() { return KEY_WOW64_64KEY; }

    template <typename T>
    static T number(const std::string& s)
    {
        T v = 0;

        std::from_chars(s.data(), s.data() + s.size(), v); // toUInt / toULongLong: 0 when not a number
        return v;
    }

    static DWORD typeOf(const std::string& t);

    static std::string nameOf(DWORD t);

    static std::string decode(DWORD type, const std::vector<char>& raw);

    static std::vector<char> encode(const std::string& type, const std::string& data);

public:
    bool get(const std::string& key, const std::string& name, RegValue* out) override;

    bool set(const std::string& key, const std::string& name, const RegValue& v, std::string* err) override;

    bool removeValue(const std::string& key, const std::string& name, std::string* err) override;

    bool keyExists(const std::string& key) override;

    RegTree snapshot(const std::string& key) override
    {
        RegTree out;

        collect(key, &out);
        return out;
    }

    bool removeTree(const std::string& key, std::string* err) override;

    bool restoreTree(const RegTree& tree, std::string* err) override;

    bool removeKeyIfEmpty(const std::string& key) override;

private:
    void collect(const std::string& key, RegTree* out);
    bool restoreKey(const std::string& name, const std::map<std::string, RegValue>& values, std::string* err);
};

} // namespace updraft::uds
