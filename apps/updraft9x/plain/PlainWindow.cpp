#include "PlainWindow.h"

#include "Calls.h"
#include "FolderChoice.h"
#include "resource.h"
#include "SystemDll.h"

#include <commctrl.h>

namespace updraft::plain_setup
{

using End = SetupRun::End;

void PlainWindow::say(const std::string& title, const std::string& text)
{
    Calls::isNt() ? MessageBoxW(nullptr, Calls::wide(text).c_str(), Calls::wide(title).c_str(), MB_ICONERROR)
                  : MessageBoxA(nullptr, Calls::ansi(text).c_str(), Calls::ansi(title).c_str(), MB_ICONERROR);
}

SetupRun::End PlainWindow::run()
{
    // By its bare name, so that the manifest gives the look of this Windows; main() took this folder out of the search
    if (const HMODULE controls =
            win9x::SystemDll::find<decltype(::SetEnvironmentVariableA)>("kernel32.dll", "SetDefaultDllDirectories")
                ? LoadLibraryA("comctl32.dll")
                : nullptr)
    {
        if (void* start = reinterpret_cast<void*>(GetProcAddress(controls, "InitCommonControls")))
        {
            reinterpret_cast<void(WINAPI*)()>(start)();
        }
    }
    else if (const auto old =
                 win9x::SystemDll::find<decltype(::InitCommonControls)>("comctl32.dll", "InitCommonControls"))
    {
        old();
    }

    s_open = this;

    const auto dialog = MAKEINTRESOURCEA(IDD_SETUP);

    Calls::isNt() ? DialogBoxParamW(m_program, MAKEINTRESOURCEW(IDD_SETUP), nullptr, &PlainWindow::procedure, 0)
                  : DialogBoxParamA(m_program, dialog, nullptr, &PlainWindow::procedure, 0);
    return m_end;
}

INT_PTR CALLBACK PlainWindow::procedure(HWND window, UINT message, WPARAM w, LPARAM)
{
    switch (message)
    {
    case WM_INITDIALOG:
        s_open->opened(window);
        return FALSE; // the focus is where it belongs
    case WM_COMMAND:
        s_open->command(LOWORD(w), HIWORD(w));
        return TRUE;
    default:
        return FALSE;
    }
}

void PlainWindow::place() const
{
    RECT at;

    GetWindowRect(m_window, &at);
    SetWindowPos(m_window, nullptr, (GetSystemMetrics(SM_CXSCREEN) - int(at.right - at.left)) / 2,
                 (GetSystemMetrics(SM_CYSCREEN) - int(at.bottom - at.top)) / 3, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void PlainWindow::opened(HWND window)
{
    const SetupList& list = m_job.list();
    const auto font = reinterpret_cast<HFONT>(SendMessageA(window, WM_GETFONT, 0, 0));
    LOGFONTA look = {};

    m_window = window;
    place();
    SendMessageA(window, WM_SETICON, ICON_BIG,
                 reinterpret_cast<LPARAM>(LoadIconA(m_program, MAKEINTRESOURCEA(IDI_SETUP))));

    if (font && GetObjectA(font, sizeof look, &look))
    {
        look.lfWeight = FW_BOLD;
        m_bold = CreateFontIndirectA(&look);
        SendMessageA(control(IDC_TITLE), WM_SETFONT, reinterpret_cast<WPARAM>(m_bold), 0);
    }

    Calls::setText(window, m_job.installs() ? list.name + " Setup" : "Remove " + list.name);
    Calls::setText(control(IDC_TITLE), list.name + " " + list.version);
    Calls::setText(control(IDC_FROM), list.publisher);
    Calls::setText(control(IDC_FOLDER), m_job.folder());
    show(Page::Ask);
}

void PlainWindow::show(Page page)
{
    m_page = page;

    const bool isAsking = page == Page::Ask;
    const bool installs = m_job.installs();
    const std::string before = m_job.present();
    std::string text = "Install in this folder:";
    std::string button = before.empty() ? "&Install" : "&Update";

    if (installs && !before.empty())
    {
        text = "Version " + before + " is installed here:";
    }

    if (!installs)
    {
        text = "Everything it installed is removed from this folder. What you put there stays:";
        button = "&Remove";
    }

    if (page == Page::Work)
    {
        text = installs ? "Installing..." : "Removing...";
    }

    if (page == Page::Done)
    {
        text = m_end == End::Failed    ? (installs ? "It is not installed." : "It is not removed.")
               : m_end == End::Restart ? "Done. Restart the computer: some old files are in use."
               : installs              ? "It is installed."
                                       : "It is removed.";
        Calls::setText(control(IDCANCEL), "Close");
    }

    Calls::setText(control(IDC_TEXT), text);
    Calls::setText(control(IDOK), button);
    visible(IDC_FOLDER, isAsking);
    visible(IDC_BROWSE, isAsking && m_job.mayChoose());
    visible(IDC_BAR, page == Page::Work);
    visible(IDOK, isAsking);
    SendMessageA(control(IDC_FOLDER), EM_SETREADONLY, m_job.mayChoose() ? FALSE : TRUE, 0);

    // Nothing is removed by a key that was meant for another window
    const int usual = isAsking && installs ? IDOK : IDCANCEL;

    SendMessageA(m_window, DM_SETDEFID, WPARAM(usual), 0);
    SendMessageA(control(IDOK), BM_SETSTYLE, usual == IDOK ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON, TRUE);
    SetFocus(control(usual));
    isAsking ? check() : Calls::setText(control(IDC_PROBLEM), page == Page::Done ? m_job.why() : "");
}

void PlainWindow::check()
{
    const std::string why = m_job.installs() ? m_job.folderProblem(Calls::textOf(control(IDC_FOLDER))) : std::string();

    Calls::setText(control(IDC_PROBLEM), why);
    EnableWindow(control(IDOK), why.empty());
}

void PlainWindow::command(int id, int what)
{
    if (id == IDCANCEL)
    {
        m_stops = true; // seen between two blocks, while it works
        return m_page == Page::Work ? void(EnableWindow(control(IDCANCEL), FALSE)) : void(EndDialog(m_window, 0));
    }

    if (id == IDOK && m_page == Page::Ask && IsWindowEnabled(control(IDOK)))
    {
        return goOn();
    }

    if (id == IDC_BROWSE && m_page == Page::Ask)
    {
        return browse();
    }

    if (id == IDC_FOLDER && what == EN_CHANGE && m_page == Page::Ask)
    {
        check();
    }
}

void PlainWindow::browse()
{
    const std::string chosen = FolderChoice::ask(m_window, "Install in a folder of its own in:");
    if (!chosen.empty())
    {
        const std::string old = m_job.folder();

        Calls::setText(control(IDC_FOLDER),
                       chosen + (chosen.ends_with('\\') ? "" : "\\") + old.substr(old.rfind('\\') + 1));
    }
}

bool PlainWindow::progress(int percent)
{
    SendMessageA(control(IDC_BAR), PBM_SETPOS, WPARAM(percent), 0);

    for (MSG message; PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE);)
    {
        if (!IsDialogMessageA(m_window, &message))
        {
            TranslateMessage(&message);
            DispatchMessageA(&message);
        }
    }

    return !m_stops;
}

void PlainWindow::goOn()
{
    const std::string folder = Calls::textOf(control(IDC_FOLDER));

    m_stops = false;
    show(Page::Work);

    const auto args = [this](int percent)
    {
        return progress(percent);
    };

    m_end = m_job.run(folder, args);

    if (m_end == End::Cancelled)
    {
        EndDialog(m_window, 0);
        return;
    }

    EnableWindow(control(IDCANCEL), TRUE);
    show(Page::Done);
}

} // namespace updraft::plain_setup
