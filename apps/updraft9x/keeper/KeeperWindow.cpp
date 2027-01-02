#include "KeeperWindow.h"

#include "Launch.h"
#include "NtFeatures.h"
#include "NtSystem.h"

namespace updraft::win9x
{

KeeperWindow::KeeperWindow()
    : m_folder(programFolder()),
      m_mark(m_host, m_folder),
      m_restarting(m_folder)
{}

std::string KeeperWindow::programFolder()
{
    char path[MAX_PATH] = {};

    GetModuleFileNameA(nullptr, path, sizeof path - 1);

    const std::string program = path;

    return program.substr(0, program.find_last_of('\\'));
}

int KeeperWindow::run(HINSTANCE program)
{
    if (FindWindowA(UPDRAFT_KEEPER_CLASS, nullptr))
    {
        return 0;
    }

    KeeperWindow keeper;
    WNDCLASSA kind = {};
    kind.lpfnWndProc = &KeeperWindow::heard;
    kind.hInstance = program;
    kind.lpszClassName = UPDRAFT_KEEPER_CLASS;

    s_one = &keeper;

    const HWND window = RegisterClassA(&kind)
                            ? CreateWindowA(UPDRAFT_KEEPER_CLASS, "", 0, 0, 0, 0, 0, nullptr, nullptr, program, nullptr)
                            : nullptr;
    if (!window || !SetTimer(window, 1, UINT(legacy::Keeper::kOften) * 1000, nullptr))
    {
        return 1;
    }

    MSG message;
    while (GetMessageA(&message, nullptr, 0, 0) > 0)
    {
        DispatchMessageA(&message);
    }

    return 0;
}

LRESULT CALLBACK KeeperWindow::heard(HWND window, UINT message, WPARAM w, LPARAM l)
{
    const bool ends = message == WM_DESTROY || (message == WM_ENDSESSION && w);
    if (ends)
    {
        KillTimer(window, 1); // Windows goes down, and takes Updraft with it
        PostQuitMessage(0);
        return 0;
    }

    if (message == UPDRAFT_KEEPER_RESTART)
    {
        constexpr UINT kSecond = 1000;

        s_one->m_restarting.begin();
        SetTimer(window, 1, kSecond, nullptr);
        return 0;
    }

    if (message == WM_TIMER)
    {
        s_one->look();
        return 0;
    }

    return DefWindowProcA(window, message, w, l);
}

void KeeperWindow::look()
{
    if (m_restarting.isOn())
    {
        return m_restarting.look();
    }

    const bool runs = FindWindowA(UPDRAFT_WINDOW_CLASS, nullptr) != nullptr;
    if (m_keeper.opens(runs, m_mark.read(), m_host.uptimeSeconds()))
    {
        Launch::open(m_folder, NtSystem::window(), "/tray");
    }
}

} // namespace updraft::win9x
