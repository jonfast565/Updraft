#include "Colleague.h"

#include "updraft/console_core/ResultsDesk.h"
#include "updraft/console_core/ScriptDesk.h"
#include "updraft/fleet_forms/PrivateScripts.h"

#include "support/AdminSession.h"

#include "../support/GuiTestNetwork.h"
#include "Ran.h"
#include "updraft/console_core/ConsoleCore.h"

using namespace updraft;
using namespace updraft::fleet_ui;

Colleague::Colleague(const Ran& r)
{
    core.scriptDesk()->setDraftsDir(r.w.dir.filePath("colleague"));

    const auto onNotice = [this](const QString& text)
    {
        if (!text.isEmpty())
        {
            said << text;
        }
    };

    QObject::connect(&core, &ConsoleCore::notice, &core, onNotice);
    REQUIRE(client.setSession(QUrl(r.w.base()), ::updraft::test::AdminSession::get()).isEmpty());
    made->show();
    client.refresh();
    made->desk()->setPlace(ConsoleDesk::Scripts);
    UPDRAFT_TRY(page()->feed()->command() == r.command, 20000);
    core.resultsDesk()->open({ r.command });
    UPDRAFT_TRY(made->results()->count() == 1, 5000);
}

void Colleague::closed() const
{
    UPDRAFT_TRY(settled(), 20000);
    REQUIRE(page()->script().isEmpty());
    UPDRAFT_COMPARE(page()->source(), QString());
    UPDRAFT_COMPARE(page()->feed()->text(), QString());
    REQUIRE(!board()->text().contains(Ran::kSecret));
    page()->setTab(ScriptsDesk::Script);
    UPDRAFT_TRY(test::QuickLook::item(made->window(), "openScriptKey"), 5000);
    REQUIRE(!test::QuickLook::enabled(made->window(), "editScript"));
    page()->setTab(ScriptsDesk::Output);
    UPDRAFT_TRY(test::QuickLook::item(made->window(), "openKey"), 5000);
    UPDRAFT_TRY(test::QuickLook::item(results(), "resultsOpenKey"), 5000);
}

void Colleague::opened() const
{
    UPDRAFT_TRY(open(), 20000);

    for (const int tab : { int(ScriptsDesk::Script), int(ScriptsDesk::Output) })
    {
        page()->setTab(tab);
        test::QuickLook::settle();

        for (const char* button : { "openScriptKey", "openKey" })
        {
            REQUIRE(!test::QuickLook::item(made->window(), button));
        }
    }

    REQUIRE(!test::QuickLook::item(results(), "resultsOpenKey"));
    REQUIRE(page()->source().contains("server")); // its copy, not what this console signed
}

QString Colleague::give(QQuickWindow* in, const char* button, const QString& file)
{
    QString why = "(not asked)";

    QObject::disconnect(&client, &QtFleetClient::keyWanted, &core, nullptr);

    const auto onKeyWanted = [&]
    {
        why = core.privateScripts()->openWith(keys::KeyRef::file(file.toStdString()));
    };

    const auto asked = QObject::connect(&client, &QtFleetClient::keyWanted, &core, onKeyWanted);

    REQUIRE(test::QuickLook::click(in, button));
    QObject::disconnect(asked);
    return why;
}
