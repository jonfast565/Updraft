// +--------------------------------------------------------------------------------------------------+
// | File:        DeskQuickSink.h                                                                     |
// | Description: A notification sink that keeps the bodies shown during remote desktop window tests. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Notification.h"
#include "updraft/ui_style/NotificationSink.h"

#include <QStringList>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

class DeskQuickSink final : public notify::NotificationSink
{
public:
    void show(const notify::Notification& n) override { bodies << n.body; }

    QStringList bodies;
};
