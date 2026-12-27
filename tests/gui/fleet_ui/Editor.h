// +--------------------------------------------------------------------------------------------------+
// | File:        Editor.h                                                                            |
// | Description: The script editor in a window, highlighting by the script's interpreter, driven by  |
// |              keys.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../support/QuickLook.h"
#include "updraft/code_edit/ScriptDocument.h"

#include <QClipboard>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QMetaObject>
#include <QShortcut>
#include <QTextBlock>

using namespace updraft;

struct Editor
{
    std::unique_ptr<QQuickWindow> window = test::QuickLook::stage("Updraft.Code", "ScriptPad", { 720, 420 });
    QQuickItem* area = test::QuickLook::item(window.get(), "script");
    code_edit::ScriptDocument* doc = window->contentItem()->findChild<code_edit::ScriptDocument*>();

    explicit Editor(const QString& interpreter, const QString& text = {})
    {
        REQUIRE((area && doc && doc->document()));
        doc->setInterpreter(interpreter);
        doc->setText(text);
    }

    QString text() const { return doc->document()->toPlainText(); }

    void key(int k, Qt::KeyboardModifiers m = {}) const { QTest::keyClick(window.get(), Qt::Key(k), m); }

    void type(const char* s) const
    {
        for (; *s; ++s)
        {
            QTest::keyClick(window.get(), *s);
        }
    }

    void all() const { QMetaObject::invokeMethod(area, "selectAll"); }

    void undo() const { QMetaObject::invokeMethod(area, "undo"); }

    void redo() const { QMetaObject::invokeMethod(area, "redo"); }

    int start() const { return area->property("selectionStart").toInt(); }

    void end() const { area->setProperty("cursorPosition", area->property("length")); }
};
