// +--------------------------------------------------------------------------------------------------+
// | File:        Colleague.h                                                                         |
// | Description: Another console on the same server, with the Scripts page open on that run and its  |
// |              results in their window.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Ran.h"
#include "updraft/console_core/ConsoleCore.h"

using namespace updraft;
using namespace updraft::fleet_ui;

// Another console on the same server, with the Scripts page open on that run and its results in their window.
struct Colleague
{
    QtFleetClient client;
    ConsoleCore core{ &client };
    std::unique_ptr<FleetWindow> made = std::make_unique<FleetWindow>(&core);
    QStringList said;

    explicit Colleague(const Ran& r);

    ScriptsDesk* page() const { return made->desk()->scripts(); }

    ResultsBoard* board() const { return made->results()->board(); }

    QQuickWindow* results() const { return made->results()->window(); }

    bool settled() const
    {
        return page()->feed()->over() && page()->locked() && board()->report().rows.size() == 1 && board()->locked() &&
               !board()->working();
    }

    bool open() const
    {
        return page()->script().contains(Ran::kSecret) && page()->feed()->text().contains(Ran::kSecret) &&
               !board()->working() && board()->text().contains(Ran::kSecret);
    }

    // Nothing of it on any page, and each offers to open it.
    void closed() const;

    void opened() const;

    // Presses the button and chooses that file: what is wrong with it, "" for nothing. The console's own file dialog is
    // left out: Qt's writes to the settings of whoever runs this.
    QString give(QQuickWindow* in, const char* button, const QString& file);
};
