// +--------------------------------------------------------------------------------------------------+
// | File:        QtSetupFixture.h                                                                    |
// | Description: Qt string overloads of the functions that build test setup packages.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Qt overloads of tests/setup/SetupFixture.h for the GUI suites, which hold paths and reasons as QString.
// The GUI suites include this in place of SetupFixture.h.
#include "../../setup/SetupFixture.h"

#include <QByteArray>
#include <QString>

#include <string>

inline bool buildHelloPackage(const QString& outPath, QString* why)
{
    std::string text;
    const bool ok = buildHelloPackage(outPath.toStdString(), &text);
    *why = QString::fromStdString(text);

    return ok;
}

inline bool buildPackageFrom(const QByteArray& script, const QString& payloadDir, const QString& outPath, QString* why)
{
    std::string text;
    const bool ok = buildPackageFrom(script.toStdString(), payloadDir.toStdString(), outPath.toStdString(), &text);
    *why = QString::fromStdString(text);

    return ok;
}
