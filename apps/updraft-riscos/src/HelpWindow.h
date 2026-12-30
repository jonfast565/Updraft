// +--------------------------------------------------------------------------------------------------+
// | File:        HelpWindow.h                                                                        |
// | Description: The help: its topics on the left, and the chosen one.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ListPane.h"
#include "TextPane.h"
#include "Window.h"

namespace updraft::riscos
{

// The help: its topics on the left, and the chosen one.
class HelpWindow : public Window
{
public:
    HelpWindow();
    void open(int topic);

protected:
    void clicked(int icon, int button, int x, int y) override;
    bool key(int code) override;

private:
    static constexpr int kWide = 1400;
    static constexpr int kHigh = 900;
    static constexpr int kTopics = 420;
    void choose(int topic);

    ListPane m_topics;
    TextPane m_text;
};

} // namespace updraft::riscos
