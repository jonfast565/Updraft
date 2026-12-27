// +--------------------------------------------------------------------------------------------------+
// | File:        Editor.h                                                                            |
// | Description: The script editor in a window with a made-up language, driven by keys.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../support/QuickLook.h"
#include "Toy.h"
#include "updraft/code_edit/ScriptDocument.h"

#include <QTextBlock>

using namespace updraft;

struct Editor
{
    std::unique_ptr<QQuickWindow> window = test::QuickLook::stage("Updraft.Code", "ScriptPad", { 640, 300 });
    QQuickItem* area = test::QuickLook::item(window.get(), "script");
    code_edit::ScriptDocument* doc = window->contentItem()->findChild<code_edit::ScriptDocument*>();

    explicit Editor(const QString& text = {})
    {
        REQUIRE((area && doc));
        doc->setLanguage(std::make_shared<Toy>());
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
};
