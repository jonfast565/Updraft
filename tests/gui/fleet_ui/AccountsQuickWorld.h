// +--------------------------------------------------------------------------------------------------+
// | File:        AccountsQuickWorld.h                                                                |
// | Description: The console's accounts page on a real server, with ways to choose an account and    |
// |              answer its questions.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../support/FleetPeople.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/people_ui/AccountsDesk.h"

#include <QAccessible>
#include <QClipboard>
#include <QGuiApplication>

using namespace updraft;
using namespace updraft::fleet_ui;

struct AccountsQuickWorld : test::FleetPeople
{
    QStringList said; // every notice

    explicit AccountsQuickWorld(const std::function<void(test::AccountsServer&)>& setUp = {})
        : test::FleetPeople(setUp)
    {
        const auto onNotice = [this](const QString& text)
        {
            said << text;
        };

        QObject::connect(&core, &ConsoleCore::notice, &core, onNotice);
    }

    AccountsDesk* accounts() const { return desk()->accounts(); }

    MyAccountDesk* me() const { return desk()->me(); }

    void open()
    {
        desk()->setPlace(ConsoleDesk::Accounts);
        UPDRAFT_TRY_COMPARE(accounts()->state(), int(AccountsDesk::Shown), 10000);
        UPDRAFT_TRY(accounts()->policy()->count() == 5, 5000);
    }

    static QString key(RowsModel* list, const QString& text);

    static QString line(RowsModel* list, const QString& text);

    static QString fact(RowsModel* facts, const QString& name);

    void choose(const QString& user) const
    {
        click("row-" + key(accounts()->list(), user));
        UPDRAFT_COMPARE(accounts()->name(), user);
        UPDRAFT_TRY(accounts()->sessions()->state() != SessionsList::Loading, 5000);
    }

    QString sure() const { return desk()->sure()->words(); }

    void say(const QString& answer) const // to the question before something is given up
    {
        UPDRAFT_TRY(test::QuickLook::item(w(), "sureSheet") || test::QuickLook::item(w(), answer), 5000);
        click(answer);
        UPDRAFT_TRY(!test::QuickLook::item(w(), answer), 5000);
    }

    bool told(const QString& part) const
    {
        const auto matches = [&](const QString& t)
        {
            return t.contains(part);
        };

        return std::ranges::any_of(said, matches);
    }

    QString focused() const { return w()->activeFocusItem() ? w()->activeFocusItem()->objectName() : QString(); }

    void tabTo(const QString& name) const;

    void press(Qt::Key k) const
    {
        QTest::keyClick(w(), k);
        test::QuickLook::settle();
    }
};
