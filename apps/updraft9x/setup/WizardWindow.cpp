#include "WizardWindow.h"

#include "Bar.h"
#include "Look.h"
#include "resource.h"

#include <algorithm>

namespace updraft::win9x
{

bool WizardWindow::run(HWND behind)
{
    WNDCLASSA kind = {};
    kind.lpfnWndProc = &WizardWindow::procedure;
    kind.cbWndExtra = DLGWINDOWEXTRA;
    kind.hInstance = m_program;
    kind.hIcon = LoadIconA(m_program, MAKEINTRESOURCEA(IDI_UPDRAFT));
    kind.hCursor = LoadCursorA(nullptr, reinterpret_cast<const char*>(IDC_ARROW));
    kind.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    kind.lpszClassName = "UpdraftSetup";
    RegisterClassA(&kind);
    s_open = this;
    const HWND window = CreateDialogParamA(m_program, Look::dialog(IDD_WIZARD), behind, nullptr, 0);

    if (!window)
    {
        return false;
    }

    opened(window);

    for (MSG message; GetMessageA(&message, nullptr, 0, 0) > 0;)
    {
        if (!m_window || !IsDialogMessageA(m_window, &message))
        {
            TranslateMessage(&message);
            DispatchMessageA(&message);
        }
    }

    return true;
}

void WizardWindow::opened(HWND window)
{
    m_window = window;

    // in the middle, or as low as it has to be not to hide the name above it; DS_CENTER is new in Windows 95
    RECT at;
    GetWindowRect(window, &at);
    const int screen = GetSystemMetrics(SM_CYSCREEN);
    const int left = screen - int(at.bottom - at.top);
    SetWindowPos(window, nullptr, (GetSystemMetrics(SM_CXSCREEN) - int(at.right - at.left)) / 2,
                 std::max(left / 2, std::min(screen / 6, left * 3 / 4)), 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

    if (const auto font = reinterpret_cast<HFONT>(SendMessageA(window, WM_GETFONT, 0, 0)); font && !Look::old())
    {
        LOGFONTA look = {};
        GetObjectA(font, sizeof look, &look);
        look.lfWeight = FW_BOLD;
        m_bold = CreateFontIndirectA(&look);
        SendMessageA(control(IDC_TITLE), WM_SETFONT, reinterpret_cast<WPARAM>(m_bold), 0);
    }

    Look::sink(control(IDC_PLACE));
    Look::sink(control(IDC_FLEET));
    show();
    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
    SetFocus(control(IDOK));
}

LRESULT CALLBACK WizardWindow::procedure(HWND window, UINT message, WPARAM w, LPARAM l)
{
    LRESULT answer = 0;
    if (s_open && s_open->m_window == window && s_open->handle(message, w, l, &answer))
    {
        return answer;
    }

    // while the dialog is made, too
    const HBRUSH paper = Look::colors(message) ? Look::paper(reinterpret_cast<HDC>(w)) : nullptr;
    return paper ? reinterpret_cast<LRESULT>(paper) : DefDlgProcA(window, message, w, l);
}

bool WizardWindow::handle(UINT message, WPARAM w, LPARAM l, LRESULT* answer)
{
    switch (message)
    {
    case WM_ERASEBKGND:
        if (!Look::old())
        {
            return false;
        }

        RECT all;
        GetClientRect(m_window, &all);
        FillRect(reinterpret_cast<HDC>(w), &all, Look::paper(reinterpret_cast<HDC>(w)));
        *answer = 1;
        return true;
    case WM_DRAWITEM:
        Bar::paint(*reinterpret_cast<const DRAWITEMSTRUCT*>(l), m_percent);
        *answer = TRUE;
        return true;
    case WM_COMMAND:
        command(LOWORD(w), HIWORD(w));
        return true;
    case WM_CLOSE:
        command(IDCANCEL, 0);
        return true;
    case WM_DESTROY:
        m_window = nullptr;
        PostQuitMessage(0);
        return false;
    default:
        return false;
    }
}

void WizardWindow::command(int id, int what)
{
    if (id == IDCANCEL)
    {
        return mayClose() ? close() : void(MessageBeep(0));
    }

    if (id == IDOK && what == 0)
    {
        return IsWindowEnabled(control(IDOK)) ? goOn() : void();
    }

    if (id == IDC_BACK)
    {
        return goBack();
    }

    if (!m_filling)
    {
        changed(id, what);
    }
}

void WizardWindow::say(int id, const std::string& text) const
{
    if (typed(id) == text)
    {
        return;
    }

    auto* self = const_cast<WizardWindow*>(this);
    self->m_filling = true;
    SetDlgItemTextA(m_window, id, text.c_str());
    self->m_filling = false;
}

std::string WizardWindow::typed(int id) const
{
    char text[1024] = "";
    GetDlgItemTextA(m_window, id, text, sizeof text);
    return text;
}

void WizardWindow::visible(int id, bool is) const
{
    ShowWindow(control(id), is ? SW_SHOW : SW_HIDE);
}

void WizardWindow::enable(int id, bool is) const
{
    if (!is && GetFocus() == control(id))
    {
        SetFocus(control(IDCANCEL)); // a disabled one would keep the keys
    }

    EnableWindow(control(id), is);
}

void WizardWindow::hidePage() const
{
    for (const int id :
    {
        IDC_PLACE, IDC_BROWSE, IDC_STARTS, IDC_NO_START, IDC_JOINS, IDC_FLEET, IDC_FLEET_BROWSE, IDC_FLEET_TEXT,
        IDC_BAR, IDC_TICK
    })
    {
        visible(id, false);
    }
}

void WizardWindow::progress(int percent)
{
    if (percent != m_percent)
    {
        m_percent = percent;
        InvalidateRect(control(IDC_BAR), nullptr, FALSE);
    }

    pump();
}

void WizardWindow::pump() const
{
    for (MSG message; PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE);)
    {
        if (m_window && IsDialogMessageA(m_window, &message))
        {
            continue;
        }

        TranslateMessage(&message);
        DispatchMessageA(&message);
    }
}

void WizardWindow::warn(const std::string& text) const
{
    MessageBoxA(m_window, text.c_str(), "Updraft Setup", MB_OK | MB_ICONINFORMATION);
}

} // namespace updraft::win9x
