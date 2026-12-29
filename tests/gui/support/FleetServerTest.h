// +--------------------------------------------------------------------------------------------------+
// | File:        FleetServerTest.h                                                                   |
// | Description: Qt-side helpers for tests that run the (std) fleet server next to Qt code.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The Qt helper the Qt suites (fleet console, fleet parity) use; the std suites have their own in tests/support.
#include "support/TestAdmin.h"
#include "support/TestMachines.h"

#include <QByteArray>
#include <QString>

// Qt-side helpers for tests that run the (std) fleet server next to Qt code.
class FleetServerTest
{
public:
    static bool start(FleetServer& s, QString* err)
    {
        std::string why;
        const bool ok = s.start(&why);
        *err = QString::fromStdString(why);

        if (ok)
        {
            updraft::test::TestMachines::of(s);
            updraft::test::TestAdmin::of(s);
        }

        return ok;
    }

    static QByteArray bodies(const FleetServer& s) // every kept POST body, one per line
    {
        QByteArray all;

        for (const std::string& b : s.receivedBodies())
        {
            all += QByteArray::fromStdString(b) + '\n';
        }

        return all;
    }

    static int count(const FleetServer& s) { return int(s.receivedBodies().size()); }
};
