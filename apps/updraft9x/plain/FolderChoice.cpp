#include "FolderChoice.h"

#include "Calls.h"
#include "SystemDll.h"

#include <shlobj.h>

namespace updraft::plain_setup
{

using win9x::SystemDll;

std::string FolderChoice::ask(HWND window, const std::string& text)
{
    CoInitialize(nullptr);

    if (Calls::isNt())
    {
        const auto browse = SystemDll::find<decltype(::SHBrowseForFolderW)>("shell32.dll", "SHBrowseForFolderW");
        const auto read = SystemDll::find<decltype(::SHGetPathFromIDListW)>("shell32.dll", "SHGetPathFromIDListW");
        const std::wstring wide = Calls::wide(text);
        wchar_t path[MAX_PATH] = L"";
        BROWSEINFOW how = {};
        how.hwndOwner = window;
        how.lpszTitle = wide.c_str();
        how.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;

        auto* const chosen = browse && read ? browse(&how) : nullptr;
        const bool isRead = chosen && read(chosen, path);

        CoTaskMemFree(chosen);
        return isRead ? Calls::utf8(path) : std::string();
    }

    char path[MAX_PATH] = "";
    BROWSEINFOA how = {};
    how.hwndOwner = window;
    how.lpszTitle = text.c_str();
    how.ulFlags = BIF_RETURNONLYFSDIRS;

    auto* const chosen = SHBrowseForFolderA(&how);
    const bool isRead = chosen && SHGetPathFromIDListA(chosen, path);

    CoTaskMemFree(chosen);
    return isRead ? Calls::fromAnsi(path) : std::string();
}

} // namespace updraft::plain_setup
