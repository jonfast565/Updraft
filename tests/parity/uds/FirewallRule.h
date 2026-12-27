// +--------------------------------------------------------------------------------------------------+
// | File:        FirewallRule.h                                                                      |
// | Description: The class FirewallRule                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/FirewallRule.h"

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

struct FirewallRule
{
    QString name;
    QString program; // executable the rule applies to (may be empty when a port is given)
    int port = 0;    // 0 = any port
    QString proto = QStringLiteral("tcp");
};

} // namespace reference
