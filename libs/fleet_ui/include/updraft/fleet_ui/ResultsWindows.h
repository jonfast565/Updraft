// +--------------------------------------------------------------------------------------------------+
// | File:        ResultsWindows.h                                                                    |
// | Description: The Qt Quick windows with results (qml/ResultsMain.qml): takes over what            |
// |              ResultsDesk opens.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/ResultsDesk.h"
#include "updraft/fleet_forms/ResultsBoard.h"
#include "updraft/fleet_ui/Export.h"

#include <QQuickWindow>
#include <QSettings>

#include <memory>
#include <vector>

namespace updraft::fleet_ui
{

// The Qt Quick windows with results (qml/ResultsMain.qml): takes over what ResultsDesk opens. One that is closed is
// gone.
class UPDRAFT_FLEET_UI_EXPORT ResultsWindows : public QObject
{
    Q_OBJECT
public:
    ResultsWindows(QtFleetClient* client, ResultsDesk* desk, QObject* parent = nullptr);
    ~ResultsWindows() override;

    void keepIn(QSettings* settings) { m_settings = settings; } // where they were; outlives this

    int count() const { return int(m_open.size()); }

    ResultsBoard* board() const { return m_open.empty() ? nullptr : &m_open.back()->board; } // of the newest

    QQuickWindow* window() const { return m_open.empty() ? nullptr : m_open.back()->window.get(); }

    void closeAll() { m_open.clear(); }

private:
    struct One
    {
        ResultsBoard board;
        std::unique_ptr<ResultsWatcher> watcher;
        std::unique_ptr<QQuickWindow> window; // before what it reads goes
    };

    void show(const ResultsDesk::Wanted& wanted);
    void drop(const One* one);
    QtFleetClient* m_client;
    ResultsDesk* m_desk;
    QSettings* m_settings = nullptr;
    std::vector<std::unique_ptr<One>> m_open;
};

} // namespace updraft::fleet_ui
