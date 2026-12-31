// +--------------------------------------------------------------------------------------------------+
// | File:        PageLinks.h                                                                         |
// | Description: What one page of the console opens on another, and what of the server's news goes   |
// |              where.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::fleet_ui
{

class ConsoleCore;
class ConsoleDesk;

// What one page of the console opens on another, and what of the server's news goes where.
class PageLinks
{
public:
    explicit PageLinks(ConsoleDesk& desk);

    void link();

private:
    void linkPackager();
    void linkHelp();
    void linkMachines();
    void linkSoftware();
    void linkKeys();
    void linkClient();
    void linkOutput();

    ConsoleDesk& m_desk;
    ConsoleCore* m_core;
};

} // namespace updraft::fleet_ui
