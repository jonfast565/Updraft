#include "ComplianceQuickWorld.h"

#include <QClipboard>
#include <QFontInfo>
#include <QGuiApplication>
#include <QJsonDocument>

using namespace updraft;
using namespace updraft::fleet_ui;

void ComplianceQuickWorld::go(const QString& user, const std::string& rules)
{
    if (!rules.empty())
    {
        UPDRAFT_COMPARE(
            s.call("PUT", "/admin/rules", s.anAdmin(), *base::Json::parse(R"({"rules":[)" + rules + "]}")).status, 200);
    }

    enter(user);
    desk()->setPlace(ConsoleDesk::Compliance);
    UPDRAFT_TRY(compliance()->state() == (rules.empty() ? ComplianceDesk::Empty : ComplianceDesk::Shown), 10000);
    UPDRAFT_TRY_COMPARE(int(core.rules().size()), rules.empty() ? 0 : compliance()->list()->count(), 10000);
    test::QuickLook::settle();
}

void ComplianceQuickWorld::page(int i) const
{
    auto* all = test::QuickLook::item(w(), "rulePages");
    QQuickItem* one = nullptr;

    REQUIRE(all);

    for (QQuickItem* row : all->childItems())
    {
        for (QQuickItem* c : row->childItems())
        {
            if (c->objectName() == "choice" + QString::number(i))
            {
                one = c;
            }
        }
    }

    REQUIRE(one);
    test::Wait::wait(60);
    QTest::mouseClick(w(), Qt::LeftButton, {}, one->mapToScene(QPointF(one->width() / 2, one->height() / 2)).toPoint());
    test::QuickLook::settle();
}
