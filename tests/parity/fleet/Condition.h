// +--------------------------------------------------------------------------------------------------+
// | File:        Condition.h                                                                         |
// | Description: A rule condition in Qt types, as the earlier Qt code judged it, to compare verdicts |
// |              with.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Condition.h"

#include <QJsonObject>
#include <QVariant>
#include <cmath>
#include <QtCore>
#include <QString>

using namespace updraft;

namespace old
{

struct Condition
{
    QString fact;
    fleet::RuleOp op = fleet::RuleOp::Eq;
    QVariant value;
};

} // namespace old
