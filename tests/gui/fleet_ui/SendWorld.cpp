#include "SendWorld.h"

#include "support/AdminSession.h"

#include "../support/FleetServerTest.h"
#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "support/Operators.h"
#include "support/Test.h"
#include "updraft/secret_store/MemoryStore.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

using namespace updraft;

SendWorld::SendWorld(int machines, const std::vector<std::string>& needsTwo)
    : fleet(test::Operators::fleet({ &alex, &sam }, needsTwo))
{
    keys::KeyRing::use(std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));

    QString err;

    REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
    report(kLab, "windows-x64", "Lab host", "1.0.0", R"({"collect.lists":"nginx"})");
    report(kLobby, "macos-arm64", "Lobby", "2.0.0", "{}");

    for (int i = 2; i < machines; ++i)
    {
        report(QStringLiteral("%1").arg(i, 16, 16, QChar(u'0')), "linux-x64", QStringLiteral("Box %1").arg(i), "1.0.0",
               "{}");
    }

    REQUIRE(client.setSession(QUrl(base()), ::updraft::test::AdminSession::get()).isEmpty());
    client.refresh();
    UPDRAFT_TRY_COMPARE(int(client.machines().size()), machines, 10000);
}

bool SendWorld::nothingInstalled(const QString& machine) const
{
    for (const QJsonValue& m : client.machines())
    {
        if (m[u"id"].toString() == machine)
        {
            return m[u"products"][0][u"installed"].toString().isEmpty();
        }
    }

    return false;
}
