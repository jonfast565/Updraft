#include "AccountsQuickWorld.h"

#include "updraft/publish/PolicyEditor.h"

#include <QAccessible>
#include <QClipboard>
#include <QGuiApplication>

using namespace updraft;
using namespace updraft::fleet_ui;

QString AccountsQuickWorld::key(RowsModel* list, const QString& text)
{
    for (const QVariantMap& row : list->rows())
    {
        if (row.value("text").toString() == text)
        {
            return row.value("key").toString();
        }
    }

    return {};
}

QString AccountsQuickWorld::line(RowsModel* list, const QString& text)
{
    for (const QVariantMap& row : list->rows())
    {
        if (row.value("text").toString() == text)
        {
            return row.value("line").toString();
        }
    }

    return {};
}

QString AccountsQuickWorld::fact(RowsModel* facts, const QString& name)
{
    for (const QVariantMap& row : facts->rows())
    {
        if (row.value("name").toString() == name)
        {
            return row.value("value").toString();
        }
    }

    return {};
}

void AccountsQuickWorld::tabTo(const QString& name) const
{
    for (int i = 0; i < 80 && focused() != name; ++i)
    {
        QTest::keyClick(w(), Qt::Key_Tab);
        test::QuickLook::settle();
    }

    REQUIRE_MESSAGE(focused() == name, qPrintable(name + " is not reached with Tab, but " + focused()));
}
