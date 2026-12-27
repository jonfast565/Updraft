// +--------------------------------------------------------------------------------------------------+
// | File:        RestartUiSink.h                                                                     |
// | Description: A notification sink that keeps the bodies of the restart notices.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Notification.h"
#include "updraft/ui_style/NotificationSink.h"

#include <QApplication>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

class RestartUiSink final : public notify::NotificationSink
{
public:
    void show(const notify::Notification& n) override { bodies << n.body; }

    QStringList bodies;
};
