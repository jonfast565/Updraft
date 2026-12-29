#include "SetupSystem.h"

#include "AdminFolder.h"
#include "FileVersion.h"
#include "NtFeatures.h"
#include "NtService.h"
#include "NtSystem.h"
#include "ProgramGroup.h"
#include "Win.h"
#include "WinComputer.h"
#include "WinRegistry.h"

namespace updraft::win9x
{

namespace
{

constexpr const char* kEntry = "HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Updraft";
constexpr const char* kProfile = "Updraft"; // in WIN.INI, where there is no such entry

}

std::string SetupSystem::refusal() const
{
    if (NtSystem::version() >= 5)
    {
        return "This Windows installs Updraft from its .msi package.";
    }

    return NtSystem::administrator() ? "" : "Only an administrator can install Updraft.";
}

const char* SetupSystem::client()
{
    return NtSystem::version() > 0 ? "updraftnt.exe" : NtSystem::client();
}

std::string SetupSystem::programFolder()
{
    char path[MAX_PATH];
    const DWORD n = GetModuleFileNameA(nullptr, path, sizeof path);
    const std::string text(path, n);

    return text.substr(0, text.rfind('\\'));
}

std::string SetupSystem::folder() const
{
    char known[MAX_PATH] = "";

    if (!NtSystem::shell95())
    {
        GetProfileStringA(kProfile, "Folder", "", known, sizeof known);
    }
    else if (const auto place = WinRegistry().read(kEntry, "InstallLocation"))
    {
        lstrcpynA(known, place->shown().c_str(), sizeof known);
    }

    if (*known && !installed(known).empty())
    {
        return known;
    }

    char windows[MAX_PATH] = "C:\\";

    GetWindowsDirectoryA(windows, sizeof windows);
    return NtSystem::shell95() ? WinComputer().places(true)["PROGRAMFILES"] + "\\Updraft"
                               : std::string(windows, 2) + "\\UPDRAFT";
}

std::string SetupSystem::badName(const std::string& name)
{
    if (name.empty() || name.find_first_of("/:*?\"<>|") != std::string::npos || name.back() == '.')
    {
        return "A folder can't have this name.";
    }

    const std::size_t dot = name.find('.');
    const std::string first = name.substr(0, dot);
    const std::string ending = dot == std::string::npos ? std::string() : name.substr(dot + 1);
    const bool fits = first.size() <= 8 && ending.size() <= 3 && name.find(' ') == std::string::npos &&
                      ending.find('.') == std::string::npos;

    return fits || !NtSystem::win31() ? "" : "Names have at most 8 letters here.";
}

std::string SetupSystem::folderProblem(const std::string& folder) const
{
    constexpr std::size_t kLongest = 120; // what goes into it has to fit, too

    if (folder.size() < 4 || folder[1] != ':' || folder[2] != '\\')
    {
        return "Write the whole path, as in C:\\UPDRAFT.";
    }

    const UINT kind = GetDriveTypeA(folder.substr(0, 3).c_str());
    if (kind != DRIVE_FIXED)
    {
        return "Updraft has to be on a disk of this computer.";
    }

    if (folder.size() > kLongest)
    {
        return "This path is too long.";
    }

    for (std::size_t from = 3; from <= folder.size();)
    {
        const std::size_t end = std::min(folder.find('\\', from), folder.size());

        if (const std::string why = badName(folder.substr(from, end - from)); !why.empty())
        {
            return why;
        }

        from = end + 1;
    }

    return {};
}

std::string SetupSystem::installed(const std::string& folder) const
{
    return FileVersion::of(folder + "\\" + client());
}

std::string SetupSystem::fleetFile() const
{
    for (const char* name : { "\\config.jsn", "\\config.json" })
    {
        const std::string file = programFolder() + name;
        if (GetFileAttributesA(file.c_str()) != INVALID_FILE_ATTRIBUTES)
        {
            return file;
        }
    }

    return {};
}

std::string SetupSystem::startLabel() const
{
    return NtSystem::version() > 0 ? "&Check for updates every hour, whoever is signed in"
                                   : InstallerSystem::startLabel();
}

// A package can't make a service or a group: those sections are only remembered.
std::vector<std::string> SetupSystem::sections(bool starts) const
{
    const bool registry = NtSystem::shell95();
    const std::string how = starts ? "SEC_START" : "SEC_NO_START";
    std::vector<std::string> out{ registry && NtSystem::version() == 0 ? how : how + "_ELSEWHERE" };

    if (registry)
    {
        out.emplace_back("SEC_MENU");
    }

    return out;
}

std::string SetupSystem::stop(const std::string& folder)
{
    constexpr int kPatience = 5;

    m_window = std::make_unique<OpenWindow>(folder);

    if (!m_window->closed())
    {
        return "Close Updraft first.";
    }

    if (NtService::there())
    {
        if (const std::string why = NtService::stop(); !why.empty())
        {
            return why;
        }
    }

    m_lock = std::make_unique<ClientLock>(kPatience);
    return *m_lock ? "" : "Updraft is working. Try again in a while.";
}

void SetupSystem::resume(const std::string&)
{
    m_lock.reset();
    m_window.reset();

    if (NtService::installed())
    {
        NtService::start(); // if not now, then with Windows
    }
}

std::string SetupSystem::prepare(const std::string& folder)
{
    const bool there = !installed(folder).empty();

    if (!Win::makeFolder(folder))
    {
        return "Cannot make the folder " + folder;
    }

    return there || NtSystem::version() == 0 ? std::string() : AdminFolder::protect(folder);
}

bool SetupSystem::run(const std::string& program, const std::string& arguments, unsigned long* code)
{
    constexpr DWORD kPatience = 120 * 1000;
    std::string line = "\"" + program + "\" " + arguments;
    STARTUPINFOA how = {};
    how.cb = sizeof how;
    how.dwFlags = STARTF_USESHOWWINDOW;
    how.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION made = {};

    if (!CreateProcessA(program.c_str(), line.data(), nullptr, nullptr, FALSE,
                        NtSystem::win31() ? 0 : CREATE_NEW_CONSOLE, nullptr, nullptr, &how, &made))
    {
        return false;
    }

    CloseHandle(made.hThread);

    const bool ended = NtSystem::ended(made.hProcess, kPatience) && GetExitCodeProcess(made.hProcess, code);

    CloseHandle(made.hProcess);
    return ended;
}

std::string SetupSystem::proof(const std::string& folder, const std::string& version)
{
    unsigned long code = 1;

    return run(folder + "\\" + client(), "is-version " + version, &code) && code == 0
               ? ""
               : "Updraft doesn't run on this Windows.";
}

std::string SetupSystem::settle(const std::string& folder, bool starts)
{
    if (!NtSystem::shell95())
    {
        // with another shell than the Program Manager there may be nobody to make it
        const std::string why = ProgramGroup::make(folder, starts && NtSystem::version() == 0);

        m_advice = why.empty() ? "" : why + "\nThere are no icons: open " + folder + "\\" + NtSystem::window() + ".";

        WriteProfileStringA(kProfile, "Folder", folder.c_str());
    }

    if (NtSystem::version() == 0 || NtService::installed() == starts)
    {
        return {};
    }

    if (!starts)
    {
        return NtService::remove();
    }

    // made by the client: Windows starts whichever program asks for it
    unsigned long code = 1;

    return run(folder + "\\" + client(), "service-install", &code) && code == 0 ? "" : "Windows made no service.";
}

void SetupSystem::unsettle(const std::string&)
{
    if (NtService::installed())
    {
        NtService::remove();
    }

    if (NtSystem::shell95())
    {
        return;
    }

    ProgramGroup::remove();
    WriteProfileStringA(kProfile, nullptr, nullptr);
}

bool SetupSystem::open(const std::string& folder)
{
    return start("\"" + folder + "\\" + NtSystem::window() + "\"", folder);
}

bool SetupSystem::read(const std::string& file)
{
    char windows[MAX_PATH] = "";

    GetWindowsDirectoryA(windows, sizeof windows);
    return start("\"" + std::string(windows) + "\\NOTEPAD.EXE\" " + file, windows);
}

bool SetupSystem::start(std::string line, const std::string& folder)
{
    const std::string program = line.substr(1, line.find('"', 1) - 1);
    STARTUPINFOA how = {};
    how.cb = sizeof how;
    PROCESS_INFORMATION made = {};

    if (!CreateProcessA(program.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &how, &made))
    {
        return false;
    }

    CloseHandle(made.hThread);
    CloseHandle(made.hProcess);
    return true;
}

} // namespace updraft::win9x
