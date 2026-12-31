// +--------------------------------------------------------------------------------------------------+
// | File:        ServerStanding.h                                                                    |
// | Description: How the server is, in the words of the window: connected or not, how changes get    |
// |              here, and how old what is shown is.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Theme.h"

#include <QString>

#include <utility>

namespace updraft::fleet_ui
{

class ConsoleCore;
class ConsoleDesk;

// How the server is, in the words of the window: connected or not, how changes get here, and how old what is shown is.
class ServerStanding
{
public:
    explicit ServerStanding(const ConsoleDesk& desk);

    std::pair<QString, ui_style::Tone> status() const;
    QString line() const;
    QString updated() const;

private:
    const ConsoleDesk& m_desk;
    ConsoleCore* m_core;
};

} // namespace updraft::fleet_ui
