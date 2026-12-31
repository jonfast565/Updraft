// +--------------------------------------------------------------------------------------------------+
// | File:        FleetPeople.h                                                                       |
// | Description: The console window on a real server with an admin, an operator and a viewer, used   |
// |              with clicks and keys.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The console's Qt Quick window against a real in-process fleet server with accounts: alice (admin), oscar (operator)
// and vera (viewer), used with clicks and keys.
#include "../../accounts/AccountsServer.h"
#include "QtKeys.h"
#include "QtTestUtil.h"
#include "QuickLook.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/secret_store/MemoryStore.h"

#include <QTemporaryDir>

namespace updraft::test
{

struct FleetPeople
{
    QTemporaryDir dir;
    AccountsServer s{ dir.filePath("fleet.sqlite").toStdString() };
    fleet_ui::QtFleetClient client;
    secret_store::MemoryStore store;
    fleet_ui::ConsoleCore core{ &client };
    std::unique_ptr<fleet_ui::FleetWindow> made;

    explicit FleetPeople(const std::function<void(AccountsServer&)>& setUp = {})
    {
        if (setUp)
        {
            setUp(s);
        }

        keys::KeyRing::use(
            std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        s.start();
        s.add("alice", accounts::Role::Admin);
        s.add("oscar", accounts::Role::Operator);
        s.add("vera", accounts::Role::Viewer);
        core.session()->setStore(&store);

        const auto open = [](const QUrl&)
        {
            return false;
        };

        core.session()->setBrowser(open);
        made = std::make_unique<fleet_ui::FleetWindow>(&core);
        made->show();
        UPDRAFT_TRY(w()->isActive(), 5000);
    }

    QQuickWindow* w() const { return made->window(); }

    fleet_ui::ConsoleDesk* desk() const { return made->desk(); }

    QUrl url() const { return QUrl(QString::fromStdString(s.base())); }

    void report(const std::string& body) const
    {
        UPDRAFT_COMPARE(Fetch::run("POST", s.base() + "/v1/report", "", R"({"reports":[)" + body + "]}").status, 200);
    }

    void type(const QString& field, const QString& text) const
    {
        QQuickItem* item = QuickLook::item(w(), field);

        REQUIRE_MESSAGE(item, qPrintable(field));
        item->forceActiveFocus();
        QTest::keyClick(w(), Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(w(), Qt::Key_Backspace);

        for (const QChar c : text)
        {
            QTest::keyClick(w(), c.toLatin1());
        }

        QuickLook::settle();
    }

    void click(const QString& name) const
    {
        UPDRAFT_TRY_MESSAGE(QuickLook::enabled(w(), name), qPrintable(name), 5000);
        Wait::wait(60);
        REQUIRE_MESSAGE(QuickLook::click(w(), name), qPrintable(name));
    }

    void enter(const QString& user, const QString& password = AccountsServer::kPassword) const
    {
        core.session()->askToSignIn(url());
        UPDRAFT_TRY(QuickLook::item(w(), "password"), 5000);
        Wait::wait(60); // the sheet gives the keyboard to its first empty field, and then to nobody else
        type("user", user);
        type("password", password);
        click("yes");
        UPDRAFT_TRY(client.connected() && desk()->account().startsWith(user), 10000);
        UPDRAFT_TRY(!QuickLook::item(w(), "signInProblem") && !QuickLook::item(w(), "password"), 5000);
    }

    // With a second factor, which the server wants before it signs anything for somebody.
    void enterTwice(const QString& user)
    {
        const std::string secret = s.enroll(s.token(user.toStdString()));

        core.session()->askToSignIn(url());
        UPDRAFT_TRY(QuickLook::item(w(), "password"), 5000);
        Wait::wait(60);
        type("user", user);
        type("password", AccountsServer::kPassword);
        click("yes");
        UPDRAFT_TRY(QuickLook::item(w(), "code"), 10000);
        Wait::wait(60);
        type("code", QString::fromStdString(s.code(secret, 1))); // each code counts once
        click("yes");
        UPDRAFT_TRY(client.connected() && desk()->account().startsWith(user), 10000);
        UPDRAFT_TRY(!QuickLook::item(w(), "code"), 5000);
    }

    void look(const QString& name) const
    {
        Wait::wait(60);
        UPDRAFT_COMPARE(QuickLook::unnamed(w()), QString());
        QuickLook::snapBoth(w(), name);
    }
};

} // namespace updraft::test
