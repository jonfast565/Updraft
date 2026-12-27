// +--------------------------------------------------------------------------------------------------+
// | File:        SingleInstance.h                                                                    |
// | Description: One tray app per user session.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"

#include <QLocalServer>
#include <QObject>
#include <QString>

namespace updraft::ui
{

// One tray app per user session. The first instance listens on a local endpoint only its user can open; a later one
// (a Start menu or login launch) asks it to show its window and then quits instead of adding a second tray icon.
class UPDRAFT_UI_EXPORT SingleInstance : public QObject
{
    Q_OBJECT
public:
    explicit SingleInstance(QString name = defaultName(), QObject* parent = nullptr);

    // true: this is the only instance (now listening). false: another one runs and was asked to show itself.
    bool claim();

    void release() { m_server.close(); } // for the one that takes over

    static QString defaultName(); // per application and user

signals:
    void showRequested();

private:
    static constexpr int kConnectMs = 500;
    QString m_name;
    QLocalServer m_server;
    void onConnection();
};

} // namespace updraft::ui
