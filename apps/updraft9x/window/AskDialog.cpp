#include "AskDialog.h"

#include "Look.h"
#include "resource.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"

namespace updraft::win9x {

bool AskDialog::ask(HWND owner, HINSTANCE program, Action action, const legacy::Contents::Question &question, std::string *answer)
{
    AskDialog d(action, question);
    if (DialogBoxParamA(program, MAKEINTRESOURCEA(IDD_ASK), owner, &AskDialog::received, reinterpret_cast<LPARAM>(&d)) != IDOK) return false;
    *answer = d.m_answer;
    return true;
}

INT_PTR CALLBACK AskDialog::received(HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_INITDIALOG) {
        SetWindowLongA(window, DWL_USER, l);
        reinterpret_cast<AskDialog *>(l)->m_window = window;
        return reinterpret_cast<AskDialog *>(l)->setUp();
    }
    auto *self = reinterpret_cast<AskDialog *>(GetWindowLongA(window, DWL_USER));
    if (Look::colors(message)) return INT_PTR(Look::paper(HDC(w)));
    if (!self || message != WM_COMMAND) return FALSE;
    if (LOWORD(w) == IDC_ANSWER && HIWORD(w) == EN_CHANGE) self->check();
    if (LOWORD(w) == IDCANCEL) EndDialog(window, IDCANCEL);
    if (LOWORD(w) == IDOK && self->check().empty()) {   // once more: a time can pass meanwhile
        self->m_answer = self->typed();
        EndDialog(window, IDOK);
    }
    return TRUE;
}

bool AskDialog::setUp()
{
    Look::sink(GetDlgItem(m_window, IDC_ANSWER));
    SetWindowTextA(m_window, m_question.title.c_str());
    SetDlgItemTextA(m_window, IDC_QUESTION, m_question.text.c_str());
    SetDlgItemTextA(m_window, IDOK, base::Text::replaceAll(m_question.button, "&", "&&").c_str());
    SetDlgItemTextA(m_window, IDC_ANSWER, m_question.answer.c_str());
    if (m_question.line) {
        SendDlgItemMessageA(m_window, IDC_ANSWER, EM_LIMITTEXT, m_question.note ? legacy::Contents::kMaxNote : legacy::Contents::kMaxLine, 0);
        check();
        return true;   // the focus is on the line
    }
    ShowWindow(GetDlgItem(m_window, IDC_ANSWER), SW_HIDE);
    SendMessageA(m_window, DM_SETDEFID, IDCANCEL, 0);
    SetFocus(GetDlgItem(m_window, IDCANCEL));
    return false;
}

std::string AskDialog::typed() const
{
    char text[legacy::Contents::kMaxNote + 8];
    return base::Text::trimmed(std::string(text, GetDlgItemTextA(m_window, IDC_ANSWER, text, sizeof text)));
}

std::string AskDialog::check() const
{
    if (!m_question.line) return {};
    const std::string why = legacy::Contents::problem(m_action, typed(), base::Time::now(), m_question.needed);
    SetDlgItemTextA(m_window, IDC_PROBLEM, why.c_str());
    EnableWindow(GetDlgItem(m_window, IDOK), why.empty());
    return why;
}

} // namespace updraft::win9x
