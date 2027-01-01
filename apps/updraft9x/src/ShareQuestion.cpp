#include "ShareQuestion.h"

#include "../window/Look.h"
#include "NtSystem.h"
#include "share.h"
#include "ShareText.h"

namespace updraft::win9x
{

legacy::Screen::Answer ShareQuestion::ask(const legacy::Screen::Question& question)
{
    using Answer = legacy::Screen::Answer;
    ShareQuestion shareQuestion(question);
    const INT_PTR said = DialogBoxParamA(GetModuleHandleA(nullptr), MAKEINTRESOURCEA(IDD_SHARE_ASK), nullptr,
                                         &ShareQuestion::received, reinterpret_cast<LPARAM>(&shareQuestion));

    return said == IDOK            ? Answer::Allowed
           : said == IDC_SHARE_SEE ? Answer::OnlySeeing
           : said == IDABORT       ? Answer::Silent
                                   : Answer::Denied;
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

    if (self && message == WM_TIMER)
    {
        return self->count(), TRUE;
    }

    const WORD button = LOWORD(w);

    if (!self || message != WM_COMMAND || (button != IDOK && button != IDCANCEL && button != IDC_SHARE_SEE))
    {
        return FALSE;
    }

    return EndDialog(window, self->left() > 0 ? button : IDABORT), TRUE;
}

void ShareQuestion::setUp()
{
    constexpr UINT kEvery = 500;

    SetDlgItemTextA(m_window, IDC_SHARE_WHO,
                    ShareText::shown(m_question.who + " wants to " + m_question.what + ".").c_str());
    SendDlgItemMessageA(m_window, IDC_SHARE_TONE, STM_SETICON,
                        reinterpret_cast<WPARAM>(LoadIconA(nullptr, MAKEINTRESOURCEA(32515))), 0); // IDI_EXCLAMATION
    count();

    if (!m_question.narrows)
    {
        ShowWindow(GetDlgItem(m_window, IDC_SHARE_SEE), SW_HIDE);
        EnableWindow(GetDlgItem(m_window, IDC_SHARE_SEE), FALSE);
    }

    // Windows 3.1 has 32 timers for all programs. Without one, nobody would say no when nobody is there.
    if (!SetTimer(m_window, 1, kEvery, nullptr))
    {
        EndDialog(m_window, IDABORT);
        return;
    }

    // Not ShowWindow: the first one does what the program was started with, and that is to hide.
    RECT rect;

    GetWindowRect(m_window, &rect);
    SetWindowPos(m_window, HWND_TOPMOST, (GetSystemMetrics(SM_CXSCREEN) - (rect.right - rect.left)) / 2,
                 (GetSystemMetrics(SM_CYSCREEN) - (rect.bottom - rect.top)) / 3, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(m_window);

    if (NtSystem::win31())
    {
        SetActiveWindow(m_window); // the same there, which does not know the other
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

} // namespace updraft::win9x
