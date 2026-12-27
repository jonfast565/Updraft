#include "ShareWindows.h"

#include "Look.h"
#include "NtSystem.h"
#include "share.h"
#include "updraft/legacy/Charset.h"

#include <algorithm>

namespace updraft::win9x
{

namespace
{

std::string shown(const std::string& text)
{
    return legacy::Charset::display(text, legacy::Charset::Name::Windows1252);
}

} // namespace

legacy::Screen::Answer ShareQuestion::ask(const legacy::Screen::Question& question)
{
    using Answer = legacy::Screen::Answer;
    ShareQuestion q(question);
    const INT_PTR said = DialogBoxParamA(GetModuleHandleA(nullptr), MAKEINTRESOURCEA(IDD_SHARE_ASK), nullptr,
                                         &ShareQuestion::received, reinterpret_cast<LPARAM>(&q));
    return said == IDOK ? Answer::Allowed : said == IDABORT ? Answer::Silent : Answer::Denied;
}

INT_PTR CALLBACK ShareQuestion::received(HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_INITDIALOG)
    {
        SetWindowLongA(window, DWL_USER, l);
        reinterpret_cast<ShareQuestion*>(l)->m_window = window;
        reinterpret_cast<ShareQuestion*>(l)->setUp();
        return FALSE; // the focus is on Deny
    }

    auto* self = reinterpret_cast<ShareQuestion*>(GetWindowLongA(window, DWL_USER));

    if (Look::colors(message))
    {
        return INT_PTR(Look::paper(HDC(w)));
    }

    if (self && message == WM_TIMER)
    {
        return self->count(), TRUE;
    }

    if (!self || message != WM_COMMAND || (LOWORD(w) != IDOK && LOWORD(w) != IDCANCEL))
    {
        return FALSE;
    }

    return EndDialog(window, self->left() > 0 ? LOWORD(w) : IDABORT), TRUE;
}

void ShareQuestion::setUp()
{
    constexpr UINT kEvery = 500;
    SetDlgItemTextA(m_window, IDC_SHARE_WHO, shown(m_question.who + " wants to " + m_question.what + ".").c_str());
    SendDlgItemMessageA(m_window, IDC_SHARE_TONE, STM_SETICON,
                        reinterpret_cast<WPARAM>(LoadIconA(nullptr, MAKEINTRESOURCEA(32515))), 0); // IDI_EXCLAMATION
    count();

    // Windows 3.1 has 32 timers for all programs. Without one, nobody would say no when nobody is there.
    if (!SetTimer(m_window, 1, kEvery, nullptr))
    {
        EndDialog(m_window, IDABORT);
        return;
    }

    // Not ShowWindow: the first one does what the program was started with, and that is to hide.
    RECT r;
    GetWindowRect(m_window, &r);
    SetWindowPos(m_window, HWND_TOPMOST, (GetSystemMetrics(SM_CXSCREEN) - (r.right - r.left)) / 2,
                 (GetSystemMetrics(SM_CYSCREEN) - (r.bottom - r.top)) / 3, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(m_window);

    if (NtSystem::win31())
    {
        SetActiveWindow(m_window); // the same there, if Win32s does not know the other
    }

    SetFocus(GetDlgItem(m_window, IDCANCEL));
    MessageBeep(MB_ICONEXCLAMATION);
}

int ShareQuestion::left() const
{
    return m_question.seconds - int((GetTickCount() - m_began) / 1000);
}

void ShareQuestion::count()
{
    if (left() <= 0)
    {
        EndDialog(m_window, IDABORT);
        return;
    }

    SetDlgItemTextA(m_window, IDC_SHARE_MORE, ("Denied by itself in " + std::to_string(left()) + " s.").c_str());
}

void ShareBanner::show(const legacy::Screen::Banner& b)
{
    if (!m_window)
    {
        m_ended = false;
        m_shown = {};
        m_window = CreateDialogParamA(GetModuleHandleA(nullptr), MAKEINTRESOURCEA(IDD_SHARE_BANNER), nullptr,
                                      &ShareBanner::received, reinterpret_cast<LPARAM>(this));

        if (!m_window)
        {
            m_ended = true;
            return;
        } // nobody would see that somebody looks

        place(GetSystemMetrics(SM_CXSCREEN), 0);
    }

    if (b == m_shown)
    {
        return;
    }

    m_shown = b;
    const std::string code =
        b.code.size() == 6 ? "Code " + b.code.substr(0, 3) + " " + b.code.substr(3) + "     " : std::string();
    SetDlgItemTextA(m_window, IDC_SHARE_WHO, shown(b.who + " can " + b.what).c_str());
    SetDlgItemTextA(m_window, IDC_SHARE_MORE, (code + std::to_string(b.minutes) + " min left").c_str());
}

void ShareBanner::hide()
{
    if (m_window)
    {
        DestroyWindow(m_window);
    }

    m_window = nullptr;
}

void ShareBanner::refresh()
{
    constexpr DWORD kEvery = 500;
    if (!m_window || GetTickCount() - m_raised < kEvery)
    {
        return;
    }

    RECT r;
    GetWindowRect(m_window, &r);
    place(r.left, r.top);
}

void ShareBanner::place(int x, int y)
{
    RECT r;
    GetWindowRect(m_window, &r);
    const int right = GetSystemMetrics(SM_CXSCREEN) - (r.right - r.left),
              bottom = GetSystemMetrics(SM_CYSCREEN) - (r.bottom - r.top);
    m_raised = GetTickCount();
    SetWindowPos(m_window, HWND_TOPMOST, std::max(0, std::min(x, right)), std::max(0, std::min(y, bottom)), 0, 0,
                 SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

INT_PTR CALLBACK ShareBanner::received(HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_INITDIALOG)
    {
        return SetWindowLongA(window, DWL_USER, l), FALSE;
    }

    if (Look::colors(message))
    {
        return INT_PTR(Look::paper(HDC(w)));
    }

    auto* self = reinterpret_cast<ShareBanner*>(GetWindowLongA(window, DWL_USER));
    return self && self->m_window == window && self->handle(message, w);
}

bool ShareBanner::handle(UINT message, WPARAM w)
{
    switch (message)
    {
    case WM_COMMAND:
        if (LOWORD(w) == IDC_SHARE_END)
        {
            m_ended = true;
        }

        return true;
    case WM_ENDSESSION:
        if (w)
        {
            m_ended = true;
        }

        return true;
    case WM_LBUTTONDOWN:
    {
        RECT r;
        GetCursorPos(&m_grip);
        GetWindowRect(m_window, &r);
        m_grip = { m_grip.x - r.left, m_grip.y - r.top };
        SetCapture(m_window);
        return true;
    }
    case WM_MOUSEMOVE:
        drag();
        return true;
    case WM_LBUTTONUP:
        ReleaseCapture();
        return true;
    default:
        return false;
    }
}

void ShareBanner::drag()
{
    POINT at;
    if (GetCapture() == m_window && GetCursorPos(&at))
    {
        place(at.x - m_grip.x, at.y - m_grip.y);
    }
}

} // namespace updraft::win9x
