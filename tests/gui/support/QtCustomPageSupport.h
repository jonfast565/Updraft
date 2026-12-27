// +--------------------------------------------------------------------------------------------------+
// | File:        QtCustomPageSupport.h                                                               |
// | Description: Qt string overloads of the custom setup page test functions.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Qt overloads of tests/setup/CustomPageSupport.h for the GUI suites, which hold scripts as QByteArray and paths as
// QString. The GUI suites include this in place of CustomPageSupport.h.
#include "../../setup/CustomPageSupport.h"

#include <QByteArray>
#include <QString>

#include <string>

inline bool buildScriptPackage(const QByteArray& source, const QString& outPath, std::string* why,
                               const QString& payloadDir = QString(), const QString& target = QString())
{
    return buildScriptPackage(source.toStdString(), outPath.toStdString(), why, payloadDir.toStdString(),
                              target.toStdString());
}

inline QString compileDiagnostics(const QByteArray& source)
{
    return QString::fromStdString(compileDiagnostics(source.toStdString()));
}
