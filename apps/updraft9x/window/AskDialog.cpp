#include "AskDialog.h"

#include "Look.h"
#include "resource.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"

namespace updraft::win9x
{

bool AskDialog::ask(HWND owner, HINSTANCE program, Action action, const legacy::Contents::Question& question,
                    std::string* answer)
{
    AskDialog dialog(action, question);

    if (DialogBoxParamA(program, MAKEINTRESOURCEA(IDD_ASK), owner, &AskDialog::received,
                        reinterpret_cast<LPARAM>(&dialog)) != IDOK)
    {
        return false;
    }

    *answer = dialog.m_answer;
    return true;
}

INT_PTR CALLBACK AskDialog::received(HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_INITDIALOG)
    {
        SetWindowLongA(window, DWL_USER, l);
        reinterpret_cast<AskDialog*>(l)->m_window = window;
        return reinterpret_cast<AskDialog*>(l)->setUp();
    }

    auto* self = reinterpret_cast<AskDialog*>(GetWindowLongA(window, DWL_USER));

    if (Look::colors(message))
    {
        return INT_PTR(Look::paper(HDC(w)));
    }

    if (!self || message != WM_COMMAND)
    {
        return FALSE;
    }

    if (LOWORD(w) == IDC_ANSWER && HIWORD(w) == EN_CHANGE)
    {
        self->check();
    }

    if (LOWORD(w) == IDCANCEL)
    {
        EndDialog(window, IDCANCEL);
    }

    if (LOWORD(w) == IDOK && self->check().empty())
    {
        // once more: a time can pass meanwhile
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
    fit();

    if (m_question.line)
    {
        SendDlgItemMessageA(m_window, IDC_ANSWER, EM_LIMITTEXT,
                            m_question.note ? legacy::Contents::kMaxNote : legacy::Contents::kMaxLine, 0);
        check();
        return true; // the focus is on the line
    }

    ShowWindow(GetDlgItem(m_window, IDC_ANSWER), SW_HIDE);
    SendMessageA(m_window, DM_SETDEFID, IDCANCEL, 0);
    SetFocus(GetDlgItem(m_window, IDCANCEL));
    return false;
}

// As high as the text needs, without the room for an answer where none is typed.
void AskDialog::fit() const
{
    const HWND text = GetDlgItem(m_window, IDC_QUESTION);
    const auto at = [this](int id)
    {
        RECT rect;
        GetWindowRect(GetDlgItem(m_window, id), &rect);
        MapWindowPoints(nullptr, m_window, reinterpret_cast<POINT*>(&rect), 2);
        return rect;
    };

    const RECT question = at(IDC_QUESTION);
    RECT needed = { 0, 0, question.right - question.left, 0 };
    const HDC dc = GetDC(text);
    const HGDIOBJ before = SelectObject(dc, reinterpret_cast<HGDIOBJ>(SendMessageA(text, WM_GETFONT, 0, 0)));
    DrawTextA(dc, m_question.text.c_str(), -1, &needed, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, before);
    ReleaseDC(text, dc);
    const int up = question.bottom - question.top - needed.bottom;
    const int upButtons =
        up + (m_question.line ? 0 : at(IDOK).top - at(IDC_ANSWER).top - (at(IDC_ANSWER).top - question.bottom) * 2);
    MoveWindow(text, question.left, question.top,
               needed.right > question.right - question.left ? needed.right : question.right - question.left,
               needed.bottom, FALSE);

    for (const int id : { IDC_ANSWER, IDC_PROBLEM, IDOK, IDCANCEL })
    {
        const RECT rect = at(id);
        MoveWindow(GetDlgItem(m_window, id), rect.left, rect.top - (id == IDOK || id == IDCANCEL ? upButtons : up),
                   rect.right - rect.left, rect.bottom - rect.top, FALSE);
    }

    RECT all;
    RECT owner;
    GetWindowRect(m_window, &all);
    GetWindowRect(GetParent(m_window), &owner);
    const int wide = all.right - all.left;
    const int high = all.bottom - all.top - upButtons;
    MoveWindow(m_window, (owner.left + owner.right - wide) / 2, (owner.top + owner.bottom - high) / 2, wide, high,
               FALSE);
}

std::string AskDialog::typed() const
{
    char text[legacy::Contents::kMaxNote + 8];
    return base::Text::trimmed(std::string(text, GetDlgItemTextA(m_window, IDC_ANSWER, text, sizeof text)));
}

std::string AskDialog::check() const
{
    if (!m_question.line)
    {
        return {};
    }

    const std::string why = legacy::Contents::problem(m_action, typed(), base::Time::now(), m_question.needed);
    SetDlgItemTextA(m_window, IDC_PROBLEM, why.c_str());
    EnableWindow(GetDlgItem(m_window, IDOK), why.empty());
    return why;
}

} // namespace updraft::win9x
