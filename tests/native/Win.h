// +--------------------------------------------------------------------------------------------------+
// | File:        Win.h                                                                               |
// | Description: The Windows APIs the suite reads back through, on UTF-8 strings.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstring>
#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <string>

// The Windows APIs the suite reads back through, on UTF-8 strings.
class Win
{
public:
    static std::wstring wide(const std::string& s);

    static std::string utf8(const wchar_t* w);

    static std::string regString(HKEY root, const std::string& key, const std::string& name, bool* found = nullptr);

    static bool regKeyExists(HKEY root, const std::string& key);

    struct Link
    {
        std::string target;
        std::string args;
        std::string icon;
    };

    static bool readShortcut(const std::string& lnk, Link* out);

    static std::string assocString(ASSOCSTR what, const std::string& ext)
    {
        wchar_t buf[1024];
        DWORD size = 1024;
        const HRESULT hr = AssocQueryStringW(ASSOCF_NONE, what, wide(ext).c_str(), L"open", buf, &size);

        return SUCCEEDED(hr) ? utf8(buf) : std::string();
    }

private:
    static void read(IShellLinkW* link, Link* out);
};
