// +--------------------------------------------------------------------------------------------------+
// | File:        MakesRoom.h                                                                         |
// | Description: The app is nearly always open, in the tray, and the agent replaces it only while it |
// |              is closed.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"
#include "updraft/ui/QtAgentClient.h"

#include <QObject>
#include <QTimer>

#include <functional>

namespace updraft::ui
{

// The app is nearly always open, in the tray, and the agent replaces it only while it is closed. So it goes by itself
// when its own update waits and nobody needs it; the agent then installs that and opens it again. On Windows its files
// are replaced under it: there it starts itself anew.
class UPDRAFT_UI_EXPORT MakesRoom : public QObject
{
    Q_OBJECT
public:
    static constexpr const char* kProduct = "updraft-window"; // agent::OwnParts::kWindow
    static constexpr const char* kAll = "updraft"; // agent::OwnUpdate::kId, which on Windows brings the window, too

    struct Facts
    {
        QString program;              // this one's file
        std::function<bool()> needed; // somebody shares the screen, an install in this process
        std::function<bool()>
            replaced; // another program is where this one was; none: that doesn't happen on this system
    };

    MakesRoom(QtAgentClient* agent, Facts facts, int everyMs = 5000, QObject* parent = nullptr);
    // One of those two.
    static bool isMine(const QString& product);
    // Whether it is its own update that waits for it: another copy of the app has nothing to do with it.
    static bool waitsFor(const QJsonArray& products, const QString& program);

signals:
    void quit();
    void startAgain();

private:
    void look();
    QtAgentClient* m_agent;
    Facts m_facts;
    QTimer m_every;
    int m_quiet = 0; // how often in a row nobody needed it
};

} // namespace updraft::ui
