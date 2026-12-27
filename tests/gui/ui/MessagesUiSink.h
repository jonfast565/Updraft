// +--------------------------------------------------------------------------------------------------+
// | File:        MessagesUiSink.h                                                                    |
// | Description: A notification sink that keeps the titles and bodies of messages shown to the user. |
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

class MessagesUiSink final : public notify::NotificationSink
{
public:
    void show(const notify::Notification& n) override
    {
        titles << n.title;
        bodies << n.body;
    }

    QStringList titles;
    QStringList bodies;
};
