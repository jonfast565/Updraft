// +--------------------------------------------------------------------------------------------------+
// | File:        TaskDef.h                                                                           |
// | Description: A scheduled task in Qt types, for the reference that writes it for each system.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/TaskDef.h"

#include <QDir>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <cmath>
#include <QtCore>
#include <QString>

namespace reference
{

struct TaskDef
{
    QString name;
    QString command;
    QString args;
    QString trigger = QStringLiteral("logon"); // logon | boot | daily
    QString at = QStringLiteral("03:00");      // HH:MM, daily only
    bool user = true;                          // per-user (no admin) instead of system-wide
};

} // namespace reference
