// +--------------------------------------------------------------------------------------------------+
// | File:        IdeUiBench.h                                                                        |
// | Description: The script IDE's window, driven by clicks and keys.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../support/QuickLook.h"
#include "IdeScripts.h"
#include "updraft/ide_ui/IdeWindow.h"

#include <QCursor>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPoint>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>

using namespace updraft;

struct IdeUiBench
{
    QTemporaryDir dir;
    QSettings settings{ dir.filePath("s.ini"), QSettings::IniFormat };
    ide_ui::IdeWindow ide{ &settings };
    ide_ui::IdeDesk& d = *ide.desk();
    QQuickWindow* w = ide.window();
    QString chosen;

    explicit IdeUiBench(const char* script = test::kForm);

    QString text() { return d.text()->text(); }

    void key(int k, Qt::KeyboardModifiers m = {}) const
    {
        QTest::keyClick(w, Qt::Key(k), m);
        test::QuickLook::settle();
    }

    void type(const char* s) const
    {
        for (; *s; ++s)
        {
            QTest::keyClick(w, *s);
        }

        test::QuickLook::settle();
    }

    void click(const char* name) const { REQUIRE_MESSAGE(test::QuickLook::click(w, QLatin1String(name)), name); }

    // into a field, in place of what is there; it stays in it
    void fill(const char* name, const char* text) const
    {
        click(name);
        key(Qt::Key_A, Qt::ControlModifier);
        type(text);
    }

    QQuickItem* item(const char* name) const { return test::QuickLook::item(w, QLatin1String(name)); }

    bool has(const char* name) const { return item(name) && item(name)->hasActiveFocus(); }

    void page()
    {
        d.showPage(0);
        test::QuickLook::settle();
    }

    void toEnd(int line)
    {
        d.goToLine(line);
        key(Qt::Key_End);
    }

    QPoint middle(const char* name) const
    {
        const QQuickItem* quickItem = item(name);

        return quickItem->mapToScene(QPointF(quickItem->width() / 2, quickItem->height() / 2)).toPoint();
    }

    void snap(const char* name, bool small = false) const;
};
