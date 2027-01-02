// +--------------------------------------------------------------------------------------------------+
// | File:        KeeperWindow.h                                                                      |
// | Description: A window nobody sees, on Windows 3.1 to Me: it opens Updraft again when that is     |
// |              gone (legacy::Keeper).                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "KeeperHost.h"
#include "Restarting.h"
#include "updraft/legacy/Keeper.h"
#include "updraft/legacy/KeeperMark.h"

#include <string>
#include <windows.h>

namespace updraft::win9x
{

// A window nobody sees, on Windows 3.1 to Me: it opens Updraft again when that is gone (legacy::Keeper). A program of
// its own, and a small one, because Windows 3.1 has little memory and starts no program twice.
class KeeperWindow
{
public:
    static int run(HINSTANCE program);

private:
    KeeperWindow();

    static std::string programFolder();
    static LRESULT CALLBACK heard(HWND window, UINT message, WPARAM w, LPARAM l);
    void look();

    KeeperHost m_host;
    std::string m_folder;
    legacy::KeeperMark m_mark;
    legacy::Keeper m_keeper;
    Restarting m_restarting;
    static inline KeeperWindow* s_one = nullptr;
};

} // namespace updraft::win9x
