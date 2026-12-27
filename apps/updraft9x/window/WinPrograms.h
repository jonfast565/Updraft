// +--------------------------------------------------------------------------------------------------+
// | File:        WinPrograms.h                                                                       |
// | Description: What runs for whoever sits there, with their own rights.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Program.h"
#include "updraft/legacy/Programs.h"

#include <string>
#include <vector>
#include <windows.h>

namespace updraft::win9x
{

// What runs for whoever sits there, with their own rights. Windows 95, 98, Me and 2000 on list all processes; Windows
// 3.1 and NT up to 4 don't, so there it is the programs with a window. On NT it is only one's own, even when this
// window has an administrator's rights.
class WinPrograms : public legacy::Programs
{
public:
    std::optional<std::vector<legacy::Program>> list(const std::vector<std::string>& services) override;
    std::string end(const legacy::Program& program, bool force) override;

private:
    struct Window
    {
        HWND handle;
        DWORD process;
        std::string title;
        std::string kind;
    }; // kind: its class

    static std::string base(const std::string& file);
    static std::string called(const std::string& file);
    static legacy::Program made(std::string id, std::string name, std::string window = {});

    static std::vector<Window> windows();                         // at the top, visible and with a title
    static bool fromProcesses(std::vector<legacy::Program>* out); // false: this Windows can't list them
    static std::vector<legacy::Program> fromWindows();
    static bool mine(HANDLE process);
    static bool sixteenBit(const std::string& file); // Windows 95 to Me would not live on without asking those
    static std::string id(DWORD process, const std::string& name, HANDLE handle);
    static DWORD processOf(const std::string& id);
};

} // namespace updraft::win9x
