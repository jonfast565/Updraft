#pragma once
// How a Qt Quick window looks and whether everyone can use it: pictures in light and dark, a name on every control,
// contrast, and finding an item by its objectName as it is on screen.
#include "updraft/quick_style/Theme.h"
#include "Snap.h"

#include <QAccessible>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

namespace updraft::test {

class QuickLook {
public:
    // The shown item of that name, or null.
    static QQuickItem *item(QQuickWindow *w, const QString &name) { return find(w->contentItem(), name); }
    static QString text(QQuickWindow *w, const QString &name)
    {
        const QQuickItem *i = item(w, name);
        return i ? i->property("text").toString() : QStringLiteral("(not shown)");
    }
    static bool enabled(QQuickWindow *w, const QString &name) { const QQuickItem *i = item(w, name); return i && i->isEnabled(); }
    // Clicks its middle, as a person would; false when it is not there or off.
    static bool click(QQuickWindow *w, const QString &name)
    {
        QQuickItem *i = item(w, name);
        if (!i || !i->isEnabled()) return false;
        Wait::wait(60);   // what just appeared is laid out with the next frame
        const QPoint middle = i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint();
        if (!QRect({}, w->size()).contains(middle)) return false;   // cut off
        QTest::mouseClick(w, Qt::LeftButton, {}, middle);
        settle();
        return true;
    }
    static void settle()
    {
        for (int i = 0; i < 5; ++i) QCoreApplication::processEvents();
    }
    // <name>-light.png and <name>-dark.png in UPDRAFT_SCREENSHOTS; ends in light mode.
    static void snapBoth(QQuickWindow *w, const QString &name)
    {
        const QString dir = qEnvironmentVariable("UPDRAFT_SCREENSHOTS");
        if (dir.isEmpty()) return;
        QDir().mkpath(dir);
        for (const bool dark : {true, false}) {
            quick_style::Theme::instance()->force(dark);
            Wait::wait(260);   // past the motion
            w->grabWindow().save(dir + u'/' + name + (dark ? QStringLiteral("-dark.png") : QStringLiteral("-light.png")));
        }
    }
    // What a screen reader could not name, "" when there is nothing.
    static QString unnamed(QQuickWindow *w)
    {
        QStringList out;
        collect(QAccessible::queryAccessibleInterface(w), out);
        return out.join(QStringLiteral(", "));
    }

private:
    static QQuickItem *find(QQuickItem *from, const QString &name)
    {
        if (!from->isVisible()) return nullptr;
        if (from->objectName() == name) return from;
        for (QQuickItem *c : from->childItems())
            if (QQuickItem *hit = find(c, name)) return hit;
        return nullptr;
    }
    static void collect(QAccessibleInterface *i, QStringList &out)
    {
        if (!i || i->state().invisible) return;
        const auto role = i->role();
        const bool control = role == QAccessible::Button || role == QAccessible::EditableText || role == QAccessible::CheckBox || role == QAccessible::ComboBox
            || role == QAccessible::List || role == QAccessible::ListItem || role == QAccessible::PageTab || role == QAccessible::MenuItem || role == QAccessible::Switch;
        if (control && i->text(QAccessible::Name).trimmed().isEmpty()) out << (i->object() ? QString::fromLatin1(i->object()->metaObject()->className()) : QStringLiteral("?"));
        for (int c = 0; c < i->childCount(); ++c) collect(i->child(c), out);
    }
};

} // namespace updraft::test
