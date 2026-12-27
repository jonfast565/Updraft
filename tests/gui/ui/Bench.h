// +--------------------------------------------------------------------------------------------------+
// | File:        Bench.h                                                                             |
// | Description: The agent's settings in its window, with the changes it asks of the helper caught   |
// |              by the test.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../support/QuickLook.h"
#include "Quiet.h"
#include "updraft/ui/AgentWindow.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#include <mutex>

using namespace updraft;

class Bench
{
public:
    explicit Bench(const QStringList& names);

    ui::SettingsDesk* desk() { return win.desk()->settings(); }

    QQuickWindow* w() { return win.window(); }

    QVariantMap row(const QString& path);

    QString from(const QString& path) { return row(path)["from"].toString(); }

    void click(const QString& name)
    {
        test::Wait::wait(150);
        REQUIRE_MESSAGE(test::QuickLook::click(w(), name), qPrintable(name));
        test::QuickLook::settle();
    }

    void look(const QString& name)
    {
        test::QuickLook::settle();
        UPDRAFT_COMPARE(test::QuickLook::unnamed(w()), QString());
        test::QuickLook::snapBoth(w(), name);
    }

    std::optional<ui::AgentHelper::Result> refuse;
    std::vector<ui::AgentHelper::Job> jobs;
    std::mutex lock;
    QTemporaryDir dir;
    QSettings settings{ dir.filePath("s.ini"), QSettings::IniFormat };
    Quiet sink;
    ui::QtAgentClient client;
    notify::Notifier notifier;
    ui::AgentWindow win;

private:
    static ui::AgentHelper::Result apply(ui::AgentHelper::Job job);
};
