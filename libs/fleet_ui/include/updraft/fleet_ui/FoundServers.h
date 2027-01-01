// +--------------------------------------------------------------------------------------------------+
// | File:        FoundServers.h                                                                      |
// | Description: The fleet servers on this network, for the console: lists them while somebody looks |
// |              at the servers, and when the one in use doesn't answer, finds out where it is now.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_find/FleetFinder.h"
#include "updraft/fleet_forms/BackgroundJob.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_ui/Export.h"

#include <QObject>
#include <QTimer>
#include <QUrl>

#include <functional>
#include <memory>
#include <vector>

namespace updraft::fleet_ui
{

// The fleet servers on this network, for the console: lists them while somebody looks at the servers, and when the one
// in use doesn't answer, finds out where it is now. Looking is done away from the window.
class UPDRAFT_FLEET_UI_EXPORT FoundServers : public QObject
{
    Q_OBJECT
public:
    using Found = fleet_find::FleetFinder::Found;
    using Make = std::function<std::shared_ptr<fleet_find::FleetFinder>()>;

    explicit FoundServers(QtFleetClient* client, QObject* parent = nullptr);

    static void setMake(Make make); // nobody is asked until it is set
    static void useSystem();        // asks the real network, and goes where servers were found before: for main() only

    void look();
    void stop();

    const std::vector<Found>& all() const { return m_all; }

    bool looking() const { return m_looking; }

    void seek(const QUrl& server); // it does not answer

signals:
    void changed();
    void moved(const QUrl& server); // it was found: what is asked of it goes to the other place now

private:
    void onConnection(bool ok);

    static constexpr int kSoonMs = 5000;
    static constexpr int kLaterMs = 120000;

    static Make s_make;

    QtFleetClient* m_client;
    std::shared_ptr<fleet_find::FleetFinder> m_finder;
    BackgroundJob m_look;
    BackgroundJob m_seek;
    QTimer m_silent;
    std::vector<Found> m_all;
    bool m_looking = false;
    bool m_seeking = false;
};

} // namespace updraft::fleet_ui
