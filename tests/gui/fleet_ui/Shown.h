// +--------------------------------------------------------------------------------------------------+
// | File:        Shown.h                                                                             |
// | Description: The window on what a collector found out about a fake fleet.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../results/FakeFleet.h"
#include "../support/QuickLook.h"
#include "support/Test.h"
#include "updraft/fleet_forms/ResultsBoard.h"
#include "updraft/quick_style/Engine.h"

#include <QClipboard>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QVariant>

using namespace updraft;
using namespace updraft::fleet_ui;

// The window on what a collector found out about a fake fleet.
struct Shown
{
    test::FakeFleet fleet;
    std::unique_ptr<results::Collector> collector;
    ResultsBoard board;
    std::unique_ptr<QQuickWindow> window = quick_style::Engine::shared().window(
        "Updraft.Fleet", "ResultsMain", { { "board", QVariant::fromValue(&board) } });

    void show(const results::Collector::Request& r)
    {
        collector = std::make_unique<results::Collector>(fleet.get(), r);
        window->show();
        again();
    }

    void again()
    {
        fleet.round(*collector);
        board.setReport(collector->report(), collector->texts(), QString::fromStdString(collector->problem()));
        settle();
    }

    void settle() const
    {
        UPDRAFT_TRY(!board.working(), 20000);
        test::QuickLook::settle();
    }

    QString group(const QString& text);

    static QStringList cells(const RowsModel* m, int row) { return m->rows()[row]["cells"].toStringList(); }

    int pick(const QString& outcome)
    {
        const int i = int(ResultsBoard::outcomes().indexOf(outcome));

        board.setOutcome(i);
        settle();
        return i;
    }
};
