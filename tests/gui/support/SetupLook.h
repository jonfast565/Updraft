// +--------------------------------------------------------------------------------------------------+
// | File:        SetupLook.h                                                                         |
// | Description: A setup window for a package, driven as a person would by what is on screen.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// A setup window for a package, driven as a person would: by what is on screen, found by objectName.
#include "QtTestUtil.h"
#include "QuickLook.h"

#include "updraft/setup_ui/SetupWindow.h"

namespace updraft::test
{

class SetupLook
{
public:
    explicit SetupLook(setup::SetupSession& s, setup_ui::Mode mode = setup_ui::Mode::Install)
        : m_shown(s, mode)
    {
        m_shown.show();
        m_shown.window()->requestActivate();
        UPDRAFT_TRY(m_shown.window()->isActive(), 5000);
        QuickLook::settle();
    }

    setup_ui::SetupWizard* wizard() { return m_shown.wizard(); }

    setup_ui::SetupWizard* operator->() { return m_shown.wizard(); }

    QQuickWindow* window() { return m_shown.window(); }

    QString text(const QString& name) { return QuickLook::text(window(), name); }

    QString title() { return text("pageTitle"); }

    QString why() { return text("why"); }

    bool shows(const QString& name) { return QuickLook::item(window(), name) != nullptr; }

    bool enabled(const QString& name) { return QuickLook::enabled(window(), name); }

    // A box says `on`, one of several says `checked`.
    bool ticked(const QString& name)
    {
        if (!shows(name))
        {
            return false;
        }

        const QQuickItem* item = QuickLook::item(window(), name);

        return item->property("on").toBool() || item->property("checked").toBool();
    }

    bool click(const QString& name) { return QuickLook::click(window(), name); }

    void next() { REQUIRE_MESSAGE(click("next"), qPrintable(title() + ": " + why())); }

    void back() { REQUIRE(click("back")); }

    void key(Qt::Key k, Qt::KeyboardModifiers m = {})
    {
        QTest::keyClick(window(), k, m);
        QuickLook::settle();
    }

    // Replaces what the field has.
    void type(const QString& name, const QString& text)
    {
        QQuickItem* field = QuickLook::item(window(), name);

        REQUIRE_MESSAGE(field, qPrintable(name));
        field->forceActiveFocus();
        QMetaObject::invokeMethod(field, "selectAll");

        if (text.isEmpty())
        {
            QTest::keyClick(window(), Qt::Key_Delete);
        }

        for (const QChar c : text)
        {
            QTest::sendKeyEvent(QTest::Click, window(), Qt::Key_unknown, QString(c), Qt::NoModifier);
        }

        QuickLook::settle();
    }

    // The problems at the fields, as they are read.
    QStringList problems()
    {
        QStringList out;

        collect(window()->contentItem(), out);
        return out;
    }

    void finish(int ms = 30000)
    {
        UPDRAFT_TRY_MESSAGE(wizard()->finished(), "the run did not end", ms);
        QuickLook::settle();
    }

    QString error() { return q(wizard()->result().error); }

    void snap(const QString& name) { QuickLook::snapBoth(window(), name); }

private:
    static void collect(const QQuickItem* i, QStringList& out)
    {
        if (!i->isVisible())
        {
            return;
        }

        if (i->objectName() == u"problem")
        {
            out << i->property("text").toString();
        }

        for (const QQuickItem* c : i->childItems())
        {
            collect(c, out);
        }
    }

    setup_ui::SetupWindow m_shown;
};

} // namespace updraft::test
