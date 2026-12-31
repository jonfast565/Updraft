// +--------------------------------------------------------------------------------------------------+
// | File:        Form.h                                                                              |
// | Description: The console's macro form with shorthands to read its steps, fields and problems.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/MacroForm.h"

#include <QString>
#include <QTemporaryDir>

using namespace updraft;

struct Form : fleet_ui::MacroForm
{
    using fleet_ui::MacroForm::MacroForm;

    QString cell(int row, const char* role) { return steps()->rows()[row].value(QLatin1String(role)).toString(); }

    void choose(int row) { setChosen(cell(row, "key")); }

    QString problemOf(const char* field)
    {
        const int row = numbers()->rowOf(QLatin1String(field));

        return row < 0 ? QStringLiteral("(no such field)") : numbers()->rows()[row].value("problem").toString();
    }

    QStringList fields();
};
