// +--------------------------------------------------------------------------------------------------+
// | File:        PageQuestions.h                                                                     |
// | Description: How the console asks the person something, each in the main window or in the one    |
// |              that asked.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::fleet_ui
{

class ConsoleCore;
class ConsoleDesk;
class RolloutPlans;

// How the console asks the person something, each in the main window or in the one that asked.
class PageQuestions
{
public:
    explicit PageQuestions(ConsoleDesk& desk);

    void link();
    void link(RolloutPlans* plans); // they ask in this window from now on

private:
    void linkSure(); // what can't be undone asks first, wherever it is done

    ConsoleDesk& m_desk;
    ConsoleCore* m_core;
};

} // namespace updraft::fleet_ui
