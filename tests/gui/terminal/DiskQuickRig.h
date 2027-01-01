// +--------------------------------------------------------------------------------------------------+
// | File:        DiskQuickRig.h                                                                      |
// | Description: An agent whose files may be looked at, a fleet server, and a console with its Files |
// |              window open.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../../libs/fleet_server/src/FleetServer.h"
#include "../support/GuiTestNetwork.h"
#include "../support/SessionConsole.h"
#include "updraft/agent/AgentService.h"
#include "updraft/session_ui/DiskDesk.h"

#include <QTimer>

using namespace updraft;

// An agent whose files may be looked at, a fleet server, and a console with its Files window open.
class DiskQuickRig
{
public:
#ifdef _WIN32
    static constexpr const char* kMarked = "old &amp;plans.txt"; // no < in a name there
#else
    static constexpr const char* kMarked = "old <b>plans.txt"; // and it stays text
#endif

    test::TempDir dir;
    test::Me me;
    std::unique_ptr<FleetServer> server;
    std::unique_ptr<test::TestNetwork> net;
    std::unique_ptr<agent::AgentService> agent;
    std::unique_ptr<test::SessionConsole> c;
    QTimer poll;
    QStringList toSend;
    QString getTo;

    explicit DiskQuickRig(bool change = true, bool limited = false); // to the folder there()

    ~DiskQuickRig()
    {
        poll.stop();
        c.reset();
    }

    fleet_ui::DiskDesk* desk() const { return static_cast<fleet_ui::DiskDesk*>(c->desk()); }

    void start(bool change) const;
    void look(const std::string& folder) const; // below there()

    std::string there(const std::string& path = {}) const; // of the machine's files
    std::string here(const std::string& path = {}) const;  // of this computer's

    static void fill(const std::string& path, const std::string& text);

    QString names() const; // in the folder that is shown
    std::string history() const;
};
