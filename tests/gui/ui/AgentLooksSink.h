// +--------------------------------------------------------------------------------------------------+
// | File:        AgentLooksSink.h                                                                    |
// | Description: A notification sink that keeps the keys of what the agent's window tests would      |
// |              show.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Notification.h"
#include "updraft/ui_style/NotificationSink.h"

#include <QStringList>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

class AgentLooksSink final : public notify::NotificationSink
{
public:
    void show(const notify::Notification& n) override { keys << n.key; }

    QStringList keys;
};
