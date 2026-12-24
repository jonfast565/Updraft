#pragma once
#include "updraft/lite/Contents.h"

#include <string>
#include <windows.h>

namespace updraft::win9x {

// One question of lite::Contents: a line of text that is checked while it is typed, or a yes. Where nothing is typed, Enter cancels.
class AskDialog {
public:
    using Action = lite::Contents::Action;
    static bool ask(HWND owner, HINSTANCE program, Action action, const lite::Contents::Question &question, std::string *answer);

private:
    AskDialog(Action action, const lite::Contents::Question &question) : m_action(action), m_question(question) {}
    static INT_PTR CALLBACK received(HWND window, UINT message, WPARAM w, LPARAM l);
    bool setUp();
    std::string typed() const;
    std::string check() const;   // shows why the text cannot be used
    HWND m_window = nullptr;
    Action m_action;
    const lite::Contents::Question &m_question;
    std::string m_answer;
};

} // namespace updraft::win9x
