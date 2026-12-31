#include "HelpWindow.h"

#include "updraft/legacy/HelpText.h"
#include "updraft/stuffit/Charset.h"

namespace updraft::riscos
{

using legacy::HelpText;

HelpWindow::HelpWindow()
    : Window({ "Updraft Help", kWide, kHigh }),
      m_topics(*this, kTopics),
      m_text(*this, kWide - kTopics - 48, true, 0)
{
    m_topics.onChoose = [this](int topic)
    {
        choose(topic);
    };
}

void HelpWindow::open(int topic)
{
    std::vector<ListPane::Row> names;

    for (const HelpText::Topic& t : HelpText::topics())
    {
        names.push_back({ t.title });
    }

    Window::open();
    m_topics.fill({ { "Topics", 100 } }, std::move(names), topic);
    m_topics.visible(true);
    m_topics.place({ 16, 16, kTopics, kHigh - 32 });
    m_text.place({ kTopics + 32, 16, kWide - kTopics - 48, kHigh - 32 });
    takeKeys();
    choose(topic);
}

void HelpWindow::choose(int topic)
{
    const auto topics = HelpText::topics();
    if (topic >= 0 && std::size_t(topic) < topics.size())
    {
        const HelpText::Topic& t = topics[std::size_t(topic)];

        m_text.show(legacy::Charset::display(t.text, legacy::Charset::Name::RiscOsLatin1));
    }
}

void HelpWindow::clicked(int, int, int, int)
{
    takeKeys();
}

bool HelpWindow::key(int code)
{
    constexpr int kEscape = 27;
    if (code == kEscape)
    {
        close();
        return true;
    }

    constexpr int kPageDown = 0x19e;
    constexpr int kPageUp = 0x19f;

    return code == kPageDown || code == kPageUp ? m_text.move(code) : m_topics.move(code);
}

} // namespace updraft::riscos
