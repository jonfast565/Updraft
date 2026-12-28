// Native Windows shortcut (.lnk) creation. Compiled only with -DUPDRAFT_WINDOWS_SUPPORT=ON on Windows.
// Not verified on Windows since its move to std C++.
#include "WindowsShell.h"

#include "updraft/base/Text.h"

#include <windows.h>
#include <shlobj.h>

namespace updraft::uds
{

namespace
{

// UTF-16 with backslashes, as the shell wants paths
std::wstring native(const std::string& s)
{
    const std::u16string text = base::Text::toUtf16(base::Text::replaceAll(s, "/", "\\"));

    return std::wstring(text.begin(), text.end());
}

std::wstring wide(const std::string& s)
{
    const std::u16string text = base::Text::toUtf16(s);

    return std::wstring(text.begin(), text.end());
}

} // namespace

void WindowsShell::notifyAssociationsChanged()
{
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr); // Explorer refreshes icons and "Open with"
}

void WindowsShell::broadcastEnvironmentChange()
{
    DWORD_PTR result = 0; // lets Explorer and new processes pick up PATH changes without a logoff

    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"Environment"), SMTO_ABORTIFHUNG,
                        5000, &result);
}

bool WindowsShell::writeShortcut(const std::string& lnk, const std::string& target, const std::string& args,
                                 const std::string& icon, const std::string& description, const std::string& workDir,
                                 std::string* err)
{
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellLinkW* link = nullptr;
    IPersistFile* file = nullptr;
    bool ok = false;

    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                   reinterpret_cast<void**>(&link))))
    {
        link->SetPath(native(target).c_str());

        if (!args.empty())
        {
            link->SetArguments(wide(args).c_str());
        }

        if (!description.empty())
        {
            link->SetDescription(wide(description).c_str());
        }

        if (!icon.empty())
        {
            link->SetIconLocation(native(icon).c_str(), 0);
        }

        if (!workDir.empty())
        {
            link->SetWorkingDirectory(native(workDir).c_str());
        }

        if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&file))))
        {
            ok = SUCCEEDED(file->Save(native(lnk).c_str(), TRUE));
            file->Release();
        }

        link->Release();
    }

    if (SUCCEEDED(init))
    {
        CoUninitialize();
    }

    if (!ok && err)
    {
        *err = "cannot create shortcut " + lnk;
    }

    return ok;
}

} // namespace updraft::uds
