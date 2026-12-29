#include "WinGround.h"

#include "Calls.h"
#include "MenuEntry.h"
#include "SystemDll.h"
#include "WinPlace.h"

#include "updraft/base/Text.h"

namespace updraft::plain_setup
{

using base::Text;

std::string WinGround::keyOf(const std::string& id)
{
    return "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + id;
}

std::string WinGround::installed(const std::string& id) const
{
    return RegKey(HKEY_LOCAL_MACHINE, keyOf(id), KEY_READ | WinPlace::view(m_list)).text("InstallLocation");
}

std::string WinGround::programOf(const SetupList& list, const std::string& folder)
{
    return folder + "\\" + Text::replaceAll(list.starts, "/", "\\");
}

std::string WinGround::folderOf(const SetupList& list, const std::string& folder)
{
    const std::string program = programOf(list, folder);

    return program.substr(0, program.rfind('\\'));
}

bool WinGround::enlist(const SetupList& list, const std::string& folder)
{
    const RegKey key(HKEY_LOCAL_MACHINE, keyOf(list.id), KEY_READ | KEY_WRITE | WinPlace::view(list),
                     RegKey::Way::Make);
    const std::string remover = folder + "\\" + std::string(SetupList::kRemover);
    const std::string picture = list.offer == SetupList::Offer::Menu ? programOf(list, folder) : remover;

    return key.write("DisplayName", list.name) && key.write("DisplayVersion", list.version) &&
           key.write("Publisher", list.publisher) && key.write("DisplayIcon", picture) &&
           key.write("InstallLocation", folder) && key.write("UninstallString", "\"" + remover + "\"") &&
           key.write("QuietUninstallString", "\"" + remover + "\" /S") &&
           key.write("EstimatedSize", DWORD(list.total() / 1024)) && key.write("NoModify", 1) &&
           key.write("NoRepair", 1);
}

bool WinGround::changePath(const std::string& folder, bool adds)
{
    if (!Calls::isNt())
    {
        return true; // it is in AUTOEXEC.BAT there, which is people's own
    }

    const RegKey key(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment",
                     KEY_READ | KEY_WRITE);
    DWORD type = REG_EXPAND_SZ;
    const std::string before = key.text("Path", &type);
    std::string after;

    if (before.empty())
    {
        return false; // never a PATH with nothing of Windows in it
    }

    for (const std::string& one : Text::split(before, ';'))
    {
        if (!one.empty() && Text::lower(one) != Text::lower(folder))
        {
            after += (after.empty() ? "" : ";") + one;
        }
    }

    after += adds ? ";" + folder : "";

    if (after == before)
    {
        return true;
    }

    if (!key.write("Path", after, type))
    {
        return false;
    }

    // Programs that are started from now on know it
    constexpr UINT kPatience = 2000;
    if (const auto tell = win9x::SystemDll::find<decltype(::SendMessageTimeoutW)>("user32.dll", "SendMessageTimeoutW"))
    {
        tell(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"Environment"), SMTO_ABORTIFHUNG, kPatience,
             nullptr);
    }

    return true;
}

std::string WinGround::enter(const SetupList& list, const std::string& folder)
{
    if (list.offer == SetupList::Offer::Menu &&
        !MenuEntry(list.name).make(programOf(list, folder), folderOf(list, folder)))
    {
        return "Windows made no entry in the Start menu.";
    }

    if (list.offer == SetupList::Offer::Path && !changePath(folderOf(list, folder), true))
    {
        return "PATH can't be changed.";
    }

    return enlist(list, folder) ? "" : "Windows' list of applications can't be changed.";
}

void WinGround::leave(const SetupList& list, const std::string& folder)
{
    if (list.offer == SetupList::Offer::Menu)
    {
        MenuEntry(list.name).remove(folder);
    }

    if (list.offer == SetupList::Offer::Path)
    {
        changePath(folderOf(list, folder), false);
    }

    RegKey::remove(HKEY_LOCAL_MACHINE, keyOf(list.id), WinPlace::view(list));
}

} // namespace updraft::plain_setup
