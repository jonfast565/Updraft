// +--------------------------------------------------------------------------------------------------+
// | File:        RegValue.h                                                                          |
// | Description: The class RegValue                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/RegValue.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QTemporaryDir>
#include <cmath>
#include <QtCore>
#include <QString>

namespace reference
{

struct RegValue
{
    QString type = QStringLiteral("sz");
    QString data;
};

} // namespace reference
