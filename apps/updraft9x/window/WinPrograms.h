#pragma once
#include "updraft/lite/Programs.h"

#include <string>
#include <vector>
#include <windows.h>

namespace updraft::win9x {

// What runs for whoever sits there, with their own rights. Windows 95, 98, Me and 2000 on list all processes; Windows 3.1 and NT up to 4 don't,
// so there it is the programs with a window. On NT it is only one's own, even when this window has an administrator's rights.
class WinPrograms : public lite::Programs {
public:
    std::optional<std::vector<lite::Program>> list(const std::vector<std::string> &services) override;
    std::string end(const lite::Program &program, bool force) override;

private:
    struct Window { HWND handle; DWORD process; std::string title, kind; };   // kind: its class
    static std::vector<Window> windows();                     // at the top, visible and with a title
    static bool fromProcesses(std::vector<lite::Program> *out);   // false: this Windows can't list them
    static std::vector<lite::Program> fromWindows();
    static bool mine(HANDLE process);
    static bool sixteenBit(const std::string &file);          // Windows 95 to Me would not live on without asking those
    static std::string id(DWORD process, const std::string &name, HANDLE handle);
    static DWORD processOf(const std::string &id);
};

} // namespace updraft::win9x
