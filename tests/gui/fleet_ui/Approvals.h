// +--------------------------------------------------------------------------------------------------+
// | File:        Approvals.h                                                                         |
// | Description: A server with a service account and the console's page of approvers, up to choosing |
// |              the root key's file.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AccountsQuickWorld.h"
#include "TrustFolder.h"

#include <QAccessible>
#include <QClipboard>
#include <QGuiApplication>

using namespace updraft;
using namespace updraft::fleet_ui;

struct Approvals : TrustFolder, AccountsQuickWorld
{
    explicit Approvals(int alexHasDays = 60, bool automates = false)
        : TrustFolder(alexHasDays),
          AccountsQuickWorld(
              [this, automates](test::AccountsServer& server)
              {
                  server.options().updates.folder = updates();
                  server.options().rootFile = at("root.pem");
                  server.options().approver = { "server-berlin", at("signer") };

                  if (automates)
                  {
                      server.options().automation = { "bot-berlin", at("automation") };
                  }
              })
    {}

    ApproversDesk* approvers() const { return accounts()->approvers(); }

    void ask(const std::string& request)
    {
        const auto answer = s.call("POST", "/admin/requests", s.token("oscar"), base::Json().set("request", request));

        REQUIRE_MESSAGE(answer.status == 200, answer.text);
    }

    void openApprovals()
    {
        enterTwice("alice");
        open();
        click("choice1");
        UPDRAFT_TRY_COMPARE(approvers()->state(), int(ApproversDesk::Shown), 10000);
        UPDRAFT_TRY(!key(approvers()->list(), "Alex from IT").isEmpty(), 5000);
    }

    void pick(const QString& text) const
    {
        UPDRAFT_TRY(!key(approvers()->list(), text).isEmpty(), 10000);
        click("row-" + key(approvers()->list(), text));
    }

    QString waitsAs(const QString& account) const;

    // The root's key, chosen from a file as a person would.
    void approve(const char* file = "root.key");

    void approvedNow(const char* file = "root.key")
    {
        approve(file);
        UPDRAFT_TRY(!test::QuickLook::item(w(), "rootSummary"), 5000);
    }

    // Everything the window shows or a screen reader says, without spaces.
    static QString allText(const QQuickItem* item);

    QString allText() const { return allText(w()->contentItem()); }

    // What whoever made the key reads out, typed as a person would.
    std::string printOf(const std::string& account) const;

    void readOut(const std::string& text)
    {
        UPDRAFT_TRY(test::QuickLook::item(w(), "readOut"), 5000);
        type("readOut", QString::fromStdString(text));
    }

    TrustFile known() const { return *keys::KnownFleet::shared().trust().file(); }

    void admitServer();
};
