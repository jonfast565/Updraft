// +--------------------------------------------------------------------------------------------------+
// | File:        Terminal.h                                                                          |
// | Description: The console's terminal view alone in a window, recording what is typed into it.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../support/QuickLook.h"
#include "updraft/session_ui/TerminalItem.h"

#include <QByteArray>
#include <QClipboard>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QPoint>
#include <QShortcut>
#include <QTextBlock>

using namespace updraft;

struct Terminal
{
    std::unique_ptr<QQuickWindow> window = test::QuickLook::stage("Updraft.Fleet", "TerminalPad", { 820, 420 });
    fleet_ui::TerminalItem* item =
        qobject_cast<fleet_ui::TerminalItem*>(test::QuickLook::item(window.get(), "terminal"));
    QByteArray typed;

    explicit Terminal(bool active = true);

    fleet_ui::TerminalPane& pane() const { return *item->pane(); }

    void key(int k, Qt::KeyboardModifiers m = {}) const { QTest::keyClick(window.get(), Qt::Key(k), m); }

    QPoint cell(int col, int row) const
    {
        const QSizeF sizeF = item->pane()->cell();

        return item->mapToScene({ 6 + (col + 0.5) * sizeF.width(), 6 + (row + 0.5) * sizeF.height() }).toPoint();
    }
};
