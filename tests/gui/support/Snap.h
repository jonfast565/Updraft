// +--------------------------------------------------------------------------------------------------+
// | File:        Snap.h                                                                              |
// | Description: Saves screenshots of widgets a test drives, only when a screenshot folder is set.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Opt-in screenshots of the windows tests drive: UPDRAFT_SCREENSHOTS=<dir> saves <dir>/<name>.png. No-op otherwise.
#include "support/Wait.h"

#include <QCoreApplication>
#include <QDir>
#include <QTest>
#include <QWidget>

namespace updraft::test
{

// `settle` = false grabs at once (mid-run states that a round of event processing would move on from).
inline void snap(QWidget* w, const QString& name, bool settle = true)
{
    const QString dir = qEnvironmentVariable("UPDRAFT_SCREENSHOTS");

    if (dir.isEmpty() || !w)
    {
        return;
    }

    QDir().mkpath(dir);

    if (settle)
    {
        for (int i = 0; i < 5; ++i)
        {
            QCoreApplication::processEvents();
            ::updraft::test::Wait::wait(40);
        } // let layouts settle
    }

    w->grab().save(dir + u'/' + name + QStringLiteral(".png"));
}

}
