#include "ClientProcess.h"

#include "NtSystem.h"

#include <cstdio>

namespace updraft::win9x
{

bool ClientProcess::start(const std::string& arguments, std::string* error)
{
    const std::string program = m_folder + "\\" + NtSystem::client();
    std::string line = "\"" + program + "\" " + arguments;
    STARTUPINFOA how = {};
    how.cb = sizeof how;
    how.dwFlags = STARTF_USESHOWWINDOW; // Windows 95 does not know CREATE_NO_WINDOW
    how.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION made = {};

    if (!CreateProcessA(program.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr,
                        m_folder.c_str(), &how, &made))
    {
        *error = std::string("Cannot start ") + NtSystem::client() + " (error " + std::to_string(GetLastError()) + ")";

        return false;
    }

    CloseHandle(made.hThread);
    m_process = made.hProcess;
    return true;
}

bool ClientProcess::ended(unsigned long* code)
{
    if (!m_process || !NtSystem::ended(m_process, 0))
    {
        return false;
    }

    GetExitCodeProcess(m_process, code);
    close();
    return true;
}

void ClientProcess::waitFor()
{
    constexpr DWORD kPatience = 5000;
    if (m_process)
    {
        NtSystem::ended(m_process, kPatience);
        close();
    }
}

bool ClientProcess::mayWork() const
{
    const HANDLE handle = CreateFileA((m_folder + "\\status.ini").c_str(), GENERIC_WRITE,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);

    if (handle == INVALID_HANDLE_VALUE)
    {
        return GetLastError() != ERROR_ACCESS_DENIED;
    }

    CloseHandle(handle);
    return true;
}

void ClientProcess::close()
{
    if (m_process)
    {
        CloseHandle(m_process);
    }

    m_process = nullptr;
}

bool ClientProcess::append(const char* name, const std::string& text) const
{
    std::FILE* file = std::fopen((m_folder + "\\" + name).c_str(), "ab");
    const bool written = file && std::fwrite(text.data(), 1, text.size(), file) == text.size();

    return file && std::fclose(file) == 0 && written;
}

std::string ClientProcess::file(const char* name) const
{
    return read(m_folder + "\\" + name);
}

std::string ClientProcess::read(const std::string& path)
{
    constexpr std::size_t kMost = 2 * 1024 * 1024;
    std::string out;
    std::FILE* file = std::fopen(path.c_str(), "rb");

    if (!file)
    {
        return out;
    }

    char part[4096];
    for (std::size_t n; out.size() < kMost && (n = std::fread(part, 1, sizeof part, file)) > 0;)
    {
        out.append(part, n);
    }

    std::fclose(file);
    return out;
}

} // namespace updraft::win9x
