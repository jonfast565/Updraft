// +--------------------------------------------------------------------------------------------------+
// | File:        RecordingSink.h                                                                     |
// | Description: A notification sink that records every notification it is asked to show.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Notification.h"
#include "updraft/ui_style/NotificationSink.h"

#include <QList>
#include <QTest>

#include <cmath>
#include <cstring>

using namespace updraft::notify;

class RecordingSink : public NotificationSink
{
public:
    void show(const Notification& n) override { shown << n; }

    QList<Notification> shown;
};
