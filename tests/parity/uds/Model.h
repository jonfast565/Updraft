// +--------------------------------------------------------------------------------------------------+
// | File:        Model.h                                                                             |
// | Description: The Qt reference's record of the variables and path entries that a shell file sets. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QStringList>
#include <doctest/doctest.h>
#include <cmath>
#include <cstring>
#include <QtCore>
#include <QMap>
#include <QString>

namespace reference
{

struct Model
{
    QMap<QString, QString> vars;
    QStringList append;
    QStringList prepend;
};

} // namespace reference
