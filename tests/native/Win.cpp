#include "Win.h"

#include "support/Dir.h"

#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <string>

using namespace updraft;

std::wstring Win::wide(const std::string& s)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring out(n > 0 ? n - 1 : 0, L'\0');

    if (n > 1)
    {
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), n);
    }

    return out;
}

std::string Win::utf8(const wchar_t* w)
{
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string out(n > 0 ? n - 1 : 0, '\0');

    if (n > 1)
    {
        WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), n, nullptr, nullptr);
    }

    return out;
}

std::string Win::regString(HKEY root, const std::string& key, const std::string& name, bool* found)
{
    wchar_t buf[1024];
    DWORD size = sizeof(buf);
    const std::wstring text = wide(key);
    const std::wstring currentWide = wide(name);
    const LSTATUS status = RegGetValueW(root, text.c_str(), name.empty() ? nullptr : currentWide.c_str(),
                                        RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, buf, &size);

    if (found)
    {
        *found = status == ERROR_SUCCESS;
    }

    return status == ERROR_SUCCESS ? utf8(buf) : std::string();
}

bool Win::regKeyExists(HKEY root, const std::string& key)
{
    HKEY otherKey = nullptr;
    const bool ok = RegOpenKeyExW(root, wide(key).c_str(), 0, KEY_READ, &otherKey) == ERROR_SUCCESS;

    if (otherKey)
    {
        RegCloseKey(otherKey);
    }

    return ok;
}

bool Win::readShortcut(const std::string& lnk, Link* out)
{
    IShellLinkW* link = nullptr;

    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                reinterpret_cast<void**>(&link))))
    {
        return false;
    }

    IPersistFile* file = nullptr;
    bool ok = false;

    if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&file))))
    {
        ok = SUCCEEDED(file->Load(wide(test::Dir::toNativeSeparators(lnk)).c_str(), STGM_READ));

        if (ok)
        {
            read(link, out);
        }

        file->Release();
    }

    link->Release();
    return ok;
}

void Win::read(IShellLinkW* link, Link* out)
{
    wchar_t buf[MAX_PATH * 2];
    int iconIndex = 0;

    if (SUCCEEDED(link->GetPath(buf, MAX_PATH * 2, nullptr, SLGP_RAWPATH)))
    {
        out->target = utf8(buf);
    }

    if (SUCCEEDED(link->GetArguments(buf, MAX_PATH * 2)))
    {
        out->args = utf8(buf);
    }

    if (SUCCEEDED(link->GetIconLocation(buf, MAX_PATH * 2, &iconIndex)))
    {
        out->icon = utf8(buf);
    }
}
