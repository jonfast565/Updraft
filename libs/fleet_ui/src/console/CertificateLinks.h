// +--------------------------------------------------------------------------------------------------+
// | File:        CertificateLinks.h                                                                  |
// | Description: Certificates that end: asked for again, named on the overview, and renewed by       |
// |              themselves only where a person keeps the main key.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::fleet_ui
{

class ConsoleCore;
class ConsoleDesk;

// Certificates that end: asked for again, named on the overview, and renewed by themselves only where a person keeps
// the main key.
class CertificateLinks
{
public:
    explicit CertificateLinks(ConsoleDesk& desk);

    void link();
    void showEnding(); // only while somebody is signed in: which fleet it is about is not known before

private:
    ConsoleDesk& m_desk;
    ConsoleCore* m_core;
};

} // namespace updraft::fleet_ui
