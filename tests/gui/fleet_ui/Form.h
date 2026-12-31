// +--------------------------------------------------------------------------------------------------+
// | File:        Form.h                                                                              |
// | Description: The form by itself: what it takes, and what it would save.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/RuleForm.h"

#include <QClipboard>
#include <QFontInfo>
#include <QGuiApplication>
#include <QJsonDocument>

using namespace updraft;
using namespace updraft::fleet_ui;

// The form by itself: what it takes, and what it would save.
struct Form
{
    RuleForm f;
    QJsonObject saved;

    explicit Form(const QJsonObject& rule = {}, const QJsonArray& rules = {});

    void type(const QString& title, const QString& fact, const QString& op, const QString& value)
    {
        f.setTitle(title);
        f.setFact(fact);
        f.setOp(int(f.ops().indexOf(op)));
        f.setValue(value);
    }
};
