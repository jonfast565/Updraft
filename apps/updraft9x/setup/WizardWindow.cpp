#include "WizardWindow.h"

#include "Look.h"
#include "SystemDll.h"
#include "resource.h"

#include <algorithm>

#include <commctrl.h>

namespace updraft::win9x
{

bool WizardWindow::run(HWND behind)
{
    if (const auto controls = SystemDll::find<decltype(::InitCommonControls)>("comctl32.dll", "InitCommonControls"))
    {
        controls(); // for the bar
    }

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
    if (s_open && s_open->m_window == window && s_open->handle(message, w))
    {
        return 0;
    }

    return DefDlgProcA(window, message, w, l);
}

bool WizardWindow::handle(UINT message, WPARAM w)
{
    switch (message)
    {
    case WM_COMMAND:
        command(LOWORD(w), HIWORD(w));
        return true;
    case WM_CLOSE:
        command(IDCANCEL, 0);
        return true;
    case WM_PAINT:
        if (!control(IDC_SIDE))
        {
            return false;
        }

        paintSide();
        return true;
    case WM_DESTROY:
        m_window = nullptr;
        PostQuitMessage(0);
        return false;
    default:
        return false;
    }
}

// Before Windows 95 no control can show a picture.
void WizardWindow::paintSide() const
{
    RECT frame;

    GetWindowRect(control(IDC_SIDE), &frame);

    POINT at{ frame.left + 1, frame.top + 1 };

    ScreenToClient(m_window, &at);

    PAINTSTRUCT paint;
    const HDC to = BeginPaint(m_window, &paint);
    const HDC from = CreateCompatibleDC(to);
    const HBITMAP picture = LoadBitmapA(m_program, MAKEINTRESOURCEA(IDB_SIDE31));
    const HGDIOBJ before = SelectObject(from, picture);

    BitBlt(to, int(at.x), int(at.y), int(frame.right - frame.left) - 2, int(frame.bottom - frame.top) - 2, from, 0, 0,
           SRCCOPY);
    SelectObject(from, before);
    DeleteObject(picture);
    DeleteDC(from);
    EndPaint(m_window, &paint);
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
        IDC_TICK, IDC_LOG
    })
    {
        visible(id, false);
    }

    showBars(false);
}

void WizardWindow::showWork(const legacy::SetupWork& work) const
{
    say(IDC_FILE_NAME, work.fileLine());
    say(IDC_ALL_NAME, work.allLine());
    SendMessageA(control(IDC_FILE_BAR), PBM_SETPOS, WPARAM(std::max(work.filePercent(), 0)), 0);
    SendMessageA(control(IDC_BAR), PBM_SETPOS, WPARAM(std::max(work.percent(), 0)), 0);
    pump();
}

// Labels paint over whatever lies on them, so the text ends above the bars.
void WizardWindow::showBars(bool is) const
{
    for (const int id : { IDC_FILE_NAME, IDC_FILE_BAR, IDC_ALL_NAME, IDC_BAR })
    {
        visible(id, is);
    }

    constexpr int kShort = 18;
    constexpr int kLong = 58;

    RECT at;

    GetWindowRect(control(IDC_TEXT), &at);

    RECT size{ 0, 0, 0, is ? kShort : kLong };

    MapDialogRect(m_window, &size);
    SetWindowPos(control(IDC_TEXT), nullptr, 0, 0, int(at.right - at.left), int(size.bottom),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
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
