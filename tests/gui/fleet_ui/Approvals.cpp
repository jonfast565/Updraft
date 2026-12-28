#include "Approvals.h"

#include "updraft/publish/PolicyEditor.h"

#include <QAccessible>
#include <QClipboard>
#include <QGuiApplication>

using namespace updraft;

QString Approvals::waitsAs(const QString& account) const
{
    for (const QVariantMap& r : approvers()->list()->rows())
    {
        if (r.value("text").toString() == account && r.value("group").toString() == "Waiting")
        {
            return r.value("line").toString();
        }
    }

    return {};
}

void Approvals::approve(const char* file)
{
    UPDRAFT_TRY(test::QuickLook::item(w(), "rootSummary"), 5000);

    auto pick = [path = QString::fromStdString(at(file))]
    {
        return path;
    };

    approvers()->root()->setPick(std::move(pick));
    REQUIRE(!test::QuickLook::enabled(w(), "yes"));
    approvers()->root()->choose();
    click("yes");
}

QString Approvals::allText(const QQuickItem* item)
{
    QString out;

    if (!item || !item->isVisible())
    {
        return out;
    }

    for (const char* name : { "text", "placeholderText" })
    {
        out += item->property(name).toString() + u'|';
    }

    if (const QAccessibleInterface* interface = QAccessible::queryAccessibleInterface(const_cast<QQuickItem*>(item)))
    {
        out += interface->text(QAccessible::Name) + u'|';
    }

    for (const QQuickItem* child : item->childItems())
    {
        out += allText(child);
    }

    return out.remove(u' ').remove(u'\n');
}

std::string Approvals::printOf(const std::string& account) const
{
    for (const certs::Renewal& r : approvers()->work()->round()->requests)
    {
        if (r.account() == account)
        {
            return r.fingerprint();
        }
    }

    return {};
}

void Approvals::admitServer()
{
    UPDRAFT_TRY_COMPARE(waitsAs("server-berlin"), QString("New account"), 10000);
    pick("server-berlin");
    click("grant");
    UPDRAFT_TRY(test::QuickLook::item(w(), "grantFor"), 5000);
    approvers()->rights()->setKind(1);
    click("yes");
    readOut(printOf("server-berlin").substr(0, 8));
    approvedNow();
    UPDRAFT_TRY(known().find("server-berlin"), 10000);
}
