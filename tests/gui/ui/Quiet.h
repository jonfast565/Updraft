// +--------------------------------------------------------------------------------------------------+
// | File:        Quiet.h                                                                             |
// | Description: A notification sink that drops every notification.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Notification.h"
#include "updraft/ui_style/NotificationSink.h"

#include <QTest>

using namespace updraft;

class Quiet final : public notify::NotificationSink
{
public:
    void show(const notify::Notification&) override {}
};
