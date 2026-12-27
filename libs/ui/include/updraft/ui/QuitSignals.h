// +--------------------------------------------------------------------------------------------------+
// | File:        QuitSignals.h                                                                       |
// | Description: Turns SIGTERM, SIGINT and SIGHUP into an ordinary quit, so whatever holds a key or  |
// |              button down for someone else lets go of it on the way out.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"

#include <QObject>

namespace updraft::ui
{

// Turns SIGTERM, SIGINT and SIGHUP into an ordinary quit, so whatever holds a key or button down for someone else lets
// go of it on the way out. Nothing to do on Windows, where a program is asked to close by a window message.
class UPDRAFT_UI_EXPORT QuitSignals : public QObject
{
    Q_OBJECT
public:
    explicit QuitSignals(QObject* parent = nullptr);
    ~QuitSignals() override;

signals:
    void quitRequested();
};

} // namespace updraft::ui
