// +--------------------------------------------------------------------------------------------------+
// | File:        SetupGuide.h                                                                        |
// | Description: How far a new fleet is, for the steps on the overview: asks what no other page has  |
// |              asked for yet, and remembers for which servers nobody wants to see them.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/SetupSteps.h"

#include <QStringList>

namespace updraft::fleet_ui
{

class ConsoleCore;
class ConsoleDesk;

// How far a new fleet is, for the steps on the overview: asks what no other page has asked for yet, and remembers for
// which servers nobody wants to see them.
class SetupGuide
{
public:
    explicit SetupGuide(ConsoleDesk& desk);

    void look();
    void ask();         // what no other page has asked the server for yet
    void hide(bool on); // for this server

    const QStringList& hidden() const { return m_hidden; }

    void setHidden(const QStringList& servers) { m_hidden = servers; }

private:
    SetupSteps::Facts facts();
    SetupSteps::State serverState();

    ConsoleDesk& m_desk;
    ConsoleCore* m_core;
    QStringList m_hidden; // the servers whose steps nobody wants to see
};

} // namespace updraft::fleet_ui
