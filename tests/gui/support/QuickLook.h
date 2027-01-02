// +--------------------------------------------------------------------------------------------------+
// | File:        QuickLook.h                                                                         |
// | Description: Checks a Qt Quick window as a person sees it: screenshots, named controls,          |
// |              contrast, and clicks on items.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// How a Qt Quick window looks and whether everyone can use it: pictures in light and dark, a name on every control,
// contrast, and finding an item by its objectName as it is on screen.
#include "Snap.h"
#include "support/Test.h"
#include "updraft/quick_style/Engine.h"
#include "updraft/quick_style/Theme.h"

#include <QAccessible>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

#include <algorithm>

namespace updraft::test
{

class QuickLook
{
public:
    // The shown item of that name, or null.
    static QQuickItem* item(QQuickWindow* w, const QString& name) { return find(w->contentItem(), name); }

    static QString text(QQuickWindow* w, const QString& name)
    {
        const QQuickItem* quickItem = item(w, name);

        return quickItem ? quickItem->property("text").toString() : QStringLiteral("(not shown)");
    }

    // Updraft's version, where the window shows it and it fits in.
    static QString version(QQuickWindow* w)
    {
        const QQuickItem* shown = item(w, QStringLiteral("updraftVersion"));
        const bool fits = shown && shown->x() >= 0 && shown->x() + shown->width() <= shown->parentItem()->width();

        return fits ? shown->property("text").toString() : QStringLiteral("(not shown)");
    }

    // Pulls an item by its middle, as a person does with the edge between two panes.
    static void pull(QQuickWindow* w, const QString& name, QPoint by)
    {
        const QQuickItem* edge = item(w, name);

        REQUIRE_MESSAGE(edge, name.toStdString());

        const QPoint from = edge->mapToScene(QPointF(edge->width() / 2, edge->height() / 2)).toPoint();

        QTest::mousePress(w, Qt::LeftButton, {}, from);
        QTest::mouseMove(w, from + by / 2);
        QTest::mouseMove(w, from + by);
        QTest::mouseRelease(w, Qt::LeftButton, {}, from + by);
        settle();
    }

    static bool enabled(QQuickWindow* w, const QString& name)
    {
        const QQuickItem* quickItem = item(w, name);

        return quickItem && quickItem->isEnabled();
    }

    // Clicks its middle, as a person would; false when it is not there or off.
    static bool click(QQuickWindow* w, const QString& name)
    {
        if (!enabled(w, name))
        {
            return false;
        }

        Wait::wait(60); // what just appeared is laid out with the next frame

        QQuickItem* quickItem = item(w, name); // only now: a list that was read again has made its rows anew

        if (!quickItem || !quickItem->isEnabled())
        {
            return false;
        }

        // a box's words, and not the button behind them that explains it: where that is depends on the letters
        const bool explained = !quickItem->property("info").toString().isEmpty();
        const qreal x = explained ? std::min(quickItem->width() / 2, 30.0) : quickItem->width() / 2;
        const QPoint middle = quickItem->mapToScene(QPointF(x, quickItem->height() / 2)).toPoint();

        if (!QRect({}, w->size()).contains(middle))
        {
            return false; // cut off
        }

        QTest::mouseClick(w, Qt::LeftButton, {}, middle);
        settle();
        return true;
    }

    // As a screen reader does it, without the mouse or the keyboard; false when it is not there or can't be.
    static bool press(QQuickWindow* w, const QString& name)
    {
        QAccessibleInterface* there = QAccessible::queryAccessibleInterface(item(w, name));

        if (!there || !canPress(there))
        {
            return false;
        }

        there->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
        settle();
        return true;
    }

    static void settle()
    {
        for (int i = 0; i < 5; ++i)
        {
            QCoreApplication::processEvents();
        }
    }

    // <name>-light.png and <name>-dark.png in UPDRAFT_SCREENSHOTS; ends in light mode.
    static void snapBoth(QQuickWindow* w, const QString& name)
    {
        const QString dir = qEnvironmentVariable("UPDRAFT_SCREENSHOTS");

        if (dir.isEmpty())
        {
            return;
        }

        QDir().mkpath(dir);

        for (const bool dark : { true, false })
        {
            quick_style::Theme::instance()->force(dark);
            Wait::wait(260); // past the motion
            w->grabWindow().save(dir + u'/' + name +
                                 (dark ? QStringLiteral("-dark.png") : QStringLiteral("-light.png")));
        }
    }

    // What a screen reader could not name, and which tabs it could not press; "" when there is nothing.
    static QString unnamed(QQuickWindow* w)
    {
        QStringList out;

        collect(QAccessible::queryAccessibleInterface(w), out);
        return out.join(QStringLiteral(", "));
    }

    // A window with one of our QML types in it, for a part that has no window of its own yet.
    static std::unique_ptr<QQuickWindow> stage(const char* module, const char* type, QSize size,
                                               const QVariantMap& properties = {})
    {
        auto window = std::make_unique<QQuickWindow>();
        QQmlComponent component(&quick_style::Engine::shared());

        component.loadFromModule(module, type);

        auto* made = qobject_cast<QQuickItem*>(component.createWithInitialProperties(properties));

        REQUIRE_MESSAGE(made, qPrintable(component.errorString()));
        made->setParent(window->contentItem());
        made->setParentItem(window->contentItem());
        made->setSize(size);
        window->resize(size);
        window->show();
        window->requestActivate();
        made->forceActiveFocus();
        UPDRAFT_TRY(window->isActive(), 5000);
        return window;
    }

private:
    static QQuickItem* find(QQuickItem* from, const QString& name)
    {
        if (!from->isVisible())
        {
            return nullptr;
        }

        if (from->objectName() == name)
        {
            return from;
        }

        for (QQuickItem* c : from->childItems())
        {
            if (QQuickItem* hit = find(c, name))
            {
                return hit;
            }
        }

        return nullptr;
    }

    static bool canPress(QAccessibleInterface* i)
    {
        QAccessibleActionInterface* actions = i->actionInterface();

        return actions && actions->actionNames().contains(QAccessibleActionInterface::pressAction());
    }

    static void collect(QAccessibleInterface* i, QStringList& out)
    {
        if (!i || i->state().invisible)
        {
            return;
        }

        constexpr auto kSwitch = QAccessible::Role(0x87); // QAccessible::Switch, which Qt 6.8 doesn't name yet
        const auto role = i->role();

        const bool control = role == QAccessible::Button || role == QAccessible::EditableText ||
                             role == QAccessible::CheckBox || role == QAccessible::ComboBox ||
                             role == QAccessible::List || role == QAccessible::ListItem ||
                             role == QAccessible::PageTab || role == QAccessible::MenuItem || role == kSwitch;
        if (control && i->text(QAccessible::Name).trimmed().isEmpty())
        {
            out << (i->object() ? QString::fromLatin1(i->object()->metaObject()->className()) : QStringLiteral("?"));
        }

        if (role == QAccessible::PageTab && !canPress(i))
        {
            out << i->text(QAccessible::Name) + QStringLiteral(" (can't be pressed)");
        }

        for (int c = 0; c < i->childCount(); ++c)
        {
            collect(i->child(c), out);
        }
    }
};

} // namespace updraft::test
