#include "ShareBanner.h"

#include "../window/Look.h"
#include "share.h"
#include "ShareText.h"

#include <algorithm>

namespace updraft::win9x
{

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
    SetDlgItemTextA(m_window, IDC_SHARE_WHO, ShareText::shown(b.who + " can " + b.what).c_str());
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

    RECT rect;
    GetWindowRect(m_window, &rect);
    place(rect.left, rect.top);
}

void ShareBanner::place(int x, int y)
{
    RECT rect;
    GetWindowRect(m_window, &rect);
    const int right = GetSystemMetrics(SM_CXSCREEN) - (rect.right - rect.left);
    const int bottom = GetSystemMetrics(SM_CYSCREEN) - (rect.bottom - rect.top);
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
        RECT rect;
        GetCursorPos(&m_grip);
        GetWindowRect(m_window, &rect);
        m_grip = { m_grip.x - rect.left, m_grip.y - rect.top };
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
