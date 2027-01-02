#include "Question.h"

#include "Desktop.h"
#include "RiscSystem.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::riscos
{

namespace
{

constexpr int kEdge = 24;
constexpr int kButton = 60;
constexpr int kField = 52;

Box framed(const Box& at) // the button that Return presses is a little larger
{
    return { at.x - 4, at.y - 4, at.wide + 8, at.high + 8 };
}

} // namespace

int Question::linesHigh(const std::string& text, int wide)
{
    return int(TextPane::broken(text, wide - 16).size()) * TextPane::kLine;
}

Question::Question(const Ask& question, Action action, const legacy::Host& host, const std::string& other)
    : Window(
    {
        question.title, kWide,
        kEdge * 3 + linesHigh(question.text, kWide - 2 * kEdge) + kButton + (question.line ? kField + 56 : 0)
    }),
      m_question(question),
      m_action(action),
      m_host(host),
      m_text(*this, kWide - 2 * kEdge, false, 1)
{
    const int high = linesHigh(question.text, kWide - 2 * kEdge);
    int y = kEdge + high + 8;

    if (question.line)
    {
        m_line = add(Look::Field, { kEdge, y, kWide - 2 * kEdge, kField }, question.answer);
        m_problem = add(Look::Label, { kEdge, y + kField + 4, kWide - 2 * kEdge, 40 });
        y += kField + 56;
    }

    y += kEdge - 8;

    const int wide = std::max(180, Desktop::width(question.button) + 48);
    const bool careful = !other.empty() && !question.line; // Return does what the button with the frame says

    const Box ok =
    {
        kWide - kEdge - wide,
        y,
        wide,
        kButton
    };

    const Box cancel =
    {
        kWide - 2 * kEdge - wide - 180,
        y,
        180,
        kButton
    };

    m_ok = add(careful ? Look::Button : Look::Default, careful ? ok : framed(ok), question.button);

    if (!other.empty())
    {
        m_cancel = add(careful ? Look::Default : Look::Button, careful ? framed(cancel) : cancel, other);
    }

    open();
    m_text.show(question.text);
    m_text.place({ kEdge, kEdge, kWide - 2 * kEdge, high });
    takeKeys(m_line);
    check();
}

bool Question::ask(Action action, const Ask& question, const legacy::Host& host, std::string* answer)
{
    Question window(question, action, host, "Cancel");
    const bool yes = window.wait(0);

    if (yes && question.line)
    {
        *answer = base::Text::trimmed(window.Window::text(window.m_line));
    }

    return yes;
}

bool Question::confirm(const std::string& title, const std::string& text, const std::string& button,
                       const legacy::Host& host)
{
    std::string none;
    Ask question;
    question.title = title;
    question.text = text;
    question.button = button;

    return ask(Action::Check, question, host, &none);
}

legacy::Host::Heard Question::tell(const legacy::Host::Notice& notice, const legacy::Host& host)
{
    Ask question;
    question.title = notice.title.empty() ? "Updraft" : legacy::Charset::display(notice.title, host.charset());
    question.text =
        legacy::Charset::display(notice.text + (notice.who.empty() ? "" : "\n\n" + notice.who), host.charset());

    const bool chooses = !notice.yes.empty();

    question.button = chooses ? notice.yes : "OK";

    Question window(question, Action::Check, host, chooses ? "OK" : "");
    const bool first = window.wait(notice.seconds);

    if (!window.m_done)
    {
        return legacy::Host::Heard::Nobody;
    }

    return chooses && first ? legacy::Host::Heard::Yes : legacy::Host::Heard::Closed;
}

bool Question::wait(int seconds)
{
    const std::uint32_t start = RiscSystem::ticks();
    Window* before = Desktop::only(this);
    const bool busy = Desktop::isBusy(); // it waits for a person now

    if (busy)
    {
        Desktop::busy(false);
    }

    while (!m_done && !Desktop::ends() && (seconds == 0 || RiscSystem::ticks() - start < std::uint32_t(seconds) * 100))
    {
        Desktop::poll(20);
    }

    if (busy)
    {
        Desktop::busy(true);
    }

    Desktop::only(before);
    return m_yes;
}

void Question::check()
{
    if (!m_question.line)
    {
        return;
    }

    const std::string why =
        legacy::Contents::problem(m_action, base::Text::trimmed(Window::text(m_line)), m_host.now(), m_question.needed);

    Window::text(m_problem, why);
    enable(m_ok, why.empty());
}

void Question::end(bool yes)
{
    check(); // once more: a time can pass meanwhile
    m_yes = yes && (!m_question.line || Window::text(m_problem).empty());
    m_done = !yes || m_yes;
}

void Question::clicked(int icon, int button, int, int)
{
    if (button != kMenu && (icon == m_ok || (icon == m_cancel && icon >= 0)))
    {
        end(icon == m_ok);
    }
}

void Question::typed(int)
{
    check();
}

bool Question::key(int code)
{
    constexpr int kReturn = 13;

    constexpr int kEscape = 27;
    if (code != kReturn && code != kEscape)
    {
        return false;
    }

    if (!m_question.line && m_cancel >= 0)
    {
        return end(false), true;
    }

    end(code == kReturn);
    return true;
}

void Question::closed()
{
    end(m_cancel < 0);
}

} // namespace updraft::riscos
