// +--------------------------------------------------------------------------------------------------+
// | File:        Question.h                                                                          |
// | Description: Asks for a yes or a line of text, and waits for it.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "TextPane.h"
#include "updraft/legacy/Contents.h"
#include "updraft/legacy/Host.h"
#include "Window.h"

#include <functional>
#include <string>

namespace updraft::riscos
{

// Asks for a yes or a line of text, and waits for it.
class Question : public Window
{
public:
    using Action = legacy::Contents::Action;
    using Ask = legacy::Contents::Question;

    static bool ask(Action action, const Ask& question, const legacy::Host& host, std::string* answer);
    static bool confirm(const std::string& title, const std::string& text, const std::string& button,
                        const legacy::Host& host);
    static legacy::Host::Heard tell( // over all other windows, for so long at most
        const legacy::Host::Notice& notice, const legacy::Host& host);

protected:
    void clicked(int icon, int button, int x, int y) override;
    void typed(int icon) override;
    bool key(int code) override;
    void closed() override;

private:
    static constexpr int kWide = 760;

    static int linesHigh(const std::string& text, int wide);

    // `other`: what the second button says, "" = there is none
    Question(const Ask& question, Action action, const legacy::Host& host, const std::string& other);

    bool wait(int seconds); // 0 = as long as it takes
    void check();
    void end(bool yes);

    Ask m_question;
    Action m_action;
    const legacy::Host& m_host;
    TextPane m_text;
    int m_line = -1;
    int m_problem = -1;
    int m_ok = -1;
    int m_cancel = -1;
    bool m_done = false;
    bool m_yes = false;
};

} // namespace updraft::riscos
