// +--------------------------------------------------------------------------------------------------+
// | File:        IdeDeskBench.h                                                                      |
// | Description: The script IDE's model without a window, with the person's choices in file dialogs  |
// |              set by the test.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "IdeScripts.h"
#include "updraft/ide_ui/FieldForm.h"
#include "updraft/ide_ui/IdeDesk.h"

#include <doctest/doctest.h>

#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>

#include <cmath>
#include <cstring>

using namespace updraft;

struct IdeDeskBench
{
    QTemporaryDir dir;
    QSettings settings{ dir.filePath("s.ini"), QSettings::IniFormat };
    ide_ui::IdeDesk d
    {
        &settings
    };
    QString chosen; // what the person picks in a dialog
    int dialogs = 0;

    explicit IdeDeskBench(const char* script = test::kForm);

    QString path(const char* name = "form.uds") const { return dir.filePath(QLatin1String(name)); }

    QString text() { return d.text()->text(); }

    ide_ui::PagesDesk& p() { return *d.pages(); }

    ide_ui::FieldForm& f() { return *p().field(); }

    void set(const QString& text)
    {
        d.text()->setText(text);
        d.check();
    }

    void label(const QString& t)
    {
        f().setLabel(t);
        f().leave();
    }

    static void least(ide_ui::NeedRow* r, const QString& t)
    {
        r->setLeast(t);
        r->leave();
    }
};
