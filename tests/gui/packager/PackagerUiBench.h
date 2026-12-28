// +--------------------------------------------------------------------------------------------------+
// | File:        PackagerUiBench.h                                                                   |
// | Description: The packager's window, driven by clicks and keys.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../support/QuickLook.h"
#include "PackagerBench.h"
#include "updraft/packager_ui/PackagerWindow.h"

#include <QDropEvent>
#include <QFileOpenEvent>
#include <QMimeData>

using namespace updraft;

struct PackagerUiBench : test::PackagerBench
{
    packager_ui::PackagerWindow made{ nullptr };
    test::PackagerDesk* desk = made.desk();
    QQuickWindow* w = made.window();

    PackagerUiBench()
    {
        take(desk);
        made.show();
        UPDRAFT_TRY(w->isActive(), 5000);
    }

    void open(const QString& path) const
    {
        test::PackagerBench::open(desk, path);
        test::QuickLook::settle();
    }

    bool sees(const QString& name) const { return test::QuickLook::item(w, name) != nullptr; }

    QString text(const QString& name) const { return test::QuickLook::text(w, name); }

    // Scrolls to it first, as someone with a mouse would.
    void click(const QString& name) const
    {
        QQuickItem* item = test::QuickLook::item(w, name);

        REQUIRE_MESSAGE(item, qPrintable(name));
        item->forceActiveFocus(Qt::TabFocusReason);
        REQUIRE_MESSAGE(test::QuickLook::click(w, name), qPrintable(name));
    }

    void type(const QString& field, const QString& text) const
    {
        QQuickItem* item = test::QuickLook::item(w, field);

        REQUIRE_MESSAGE(item, qPrintable(field));
        item->forceActiveFocus();
        write(text);
    }

    void write(const QString& text) const; // over what is in the field that has the keyboard

    void key(Qt::Key k, Qt::KeyboardModifiers with = {}) const
    {
        QTest::keyClick(w, k, with);
        test::QuickLook::settle();
    }

    QString focused() const { return w->activeFocusItem() ? w->activeFocusItem()->objectName() : QString(); }

    // With Tab alone; fails when it can't be reached.
    void tabTo(const QString& name) const;

    QString message() const { return sees("message") ? text("messageText") : QString(); }

    // The usual size, and the smallest.
    void look(const QString& name) const;
};
