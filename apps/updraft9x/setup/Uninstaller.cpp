#include "Uninstaller.h"

#include "NtSystem.h"
#include "SetupSystem.h"
#include "SystemDll.h"
#include "WinComputer.h"

namespace updraft::win9x
{

std::string Uninstaller::self()
{
    char path[MAX_PATH];
    const DWORD n = GetModuleFileNameA(nullptr, path, sizeof path);

    return std::string(path, n);
}

bool Uninstaller::isIt()
{
    const std::string path = self();

    return lstrcmpiA(path.substr(path.rfind('\\') + 1).c_str(), "UNINST.EXE") == 0;
}

std::string Uninstaller::folderFrom(const std::string& line)
{
    const std::size_t at = line.find(kFrom);

    return at == std::string::npos ? std::string() : line.substr(at + std::string(kFrom).size());
}

bool Uninstaller::goOnAsCopy()
{
    const std::string temporary = WinComputer().places(true)["TEMP"];
    const std::string copy = temporary + "\\UPDUNIN.EXE";

    const auto duplicate = SystemDll::find<decltype(::CopyFileA)>("kernel32.dll", "CopyFileA");

    if (!duplicate || !duplicate(self().c_str(), copy.c_str(), FALSE))
    {
        return false;
    }

    if (NtSystem::win31()) // there the copy is the 16-bit program, and what it starts lies beside it
    {
        const std::string program = copy.substr(0, copy.size() - 3) + "32";
        const std::string starter = SetupSystem::programFolder() + "\\" + NtSystem::remover();
        if (!duplicate(self().c_str(), program.c_str(), FALSE) || !duplicate(starter.c_str(), copy.c_str(), FALSE))
        {
            return false;
        }
    }

    std::string line = "\"" + copy + "\" " + kFrom + SetupSystem::programFolder();
    STARTUPINFOA how = {};
    how.cb = sizeof how;
    PROCESS_INFORMATION made = {};

    // Not in the client's folder: nobody can remove the one a program is in.
    if (!CreateProcessA(copy.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, temporary.c_str(), &how, &made))
    {
        return false;
    }

    CloseHandle(made.hThread);
    CloseHandle(made.hProcess);
    return true;
}

void Uninstaller::waitFor(const std::string& folder)
{
    const std::string file = folder + "\\UNINST.EXE";
    for (int i = 0; i < 50; ++i)
    {
        const HANDLE handle = CreateFileA(file.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (handle != INVALID_HANDLE_VALUE)
        {
            CloseHandle(handle);
            return;
        }

        if (GetLastError() == ERROR_FILE_NOT_FOUND)
        {
            return;
        }

        NtSystem::yield();
        Sleep(100);
    }
}

// Windows 3.1 has no such list: there the copy stays among the temporary files.
void Uninstaller::removeCopy()
{
    const std::string copy = self();

    if (NtSystem::version() == 0)
    {
        if (NtSystem::shell95())
        {
            WritePrivateProfileStringA("Rename", "NUL", NtSystem::shortPath(copy).c_str(), "wininit.ini");
        }

        return;
    }

    if (const auto move = SystemDll::find<decltype(::MoveFileExA)>("kernel32.dll", "MoveFileExA"))
    {
        move(copy.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
    }
}

} // namespace updraft::win9x
