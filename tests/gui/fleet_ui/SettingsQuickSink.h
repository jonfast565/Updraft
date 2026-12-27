// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsQuickSink.h                                                                 |
// | Description: A notification sink that drops everything, for the console's settings tests.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Notification.h"
#include "updraft/ui_style/NotificationSink.h"

#include <QMetaProperty>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

struct SettingsQuickSink final : notify::NotificationSink
{
    void show(const notify::Notification&) override {}
};
