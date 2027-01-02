#include "Launch.h"

#include <windows.h>

namespace updraft::win9x
{

bool Launch::open(const std::string& folder, const char* program, const std::string& words)
{
    const std::string path = folder + "\\" + program;
    std::string line = "\"" + path + "\"" + (words.empty() ? "" : " " + words);
    STARTUPINFOA how = {};
    how.cb = sizeof how;

    PROCESS_INFORMATION made = {};

    if (!CreateProcessA(path.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &how, &made))
    {
        return false;
    }

    CloseHandle(made.hThread);
    CloseHandle(made.hProcess);
    return true;
}

} // namespace updraft::win9x
