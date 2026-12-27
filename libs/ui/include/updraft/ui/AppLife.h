// +--------------------------------------------------------------------------------------------------+
// | File:        AppLife.h                                                                           |
// | Description: The app lives in the tray, so closing its window leaves it running.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"

#include <QObject>
#include <QTimer>

#include <functional>

namespace updraft::ui
{

// The app lives in the tray, so closing its window leaves it running. Without a tray nobody could find it again: then
// it quits with its window, once nothing it is needed for is under way.
class UPDRAFT_UI_EXPORT AppLife : public QObject
{
    Q_OBJECT
public:
    struct Facts
    {
        std::function<bool()> reachable; // a tray icon is there, or may still appear
        std::function<bool()> needed;    // an install in this process, somebody sharing the screen
    };

    AppLife(Facts facts, int everyMs = 2000, QObject* parent = nullptr);
    static bool windowOpen();
    void check(); // after the window was closed; looks again until it is settled

signals:
    void quit();

private:
    Facts m_facts;
    QTimer m_again;
};

} // namespace updraft::ui
