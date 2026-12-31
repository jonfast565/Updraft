// +--------------------------------------------------------------------------------------------------+
// | File:        SessionQuickWorld.h                                                                 |
// | Description: The console's sign-in against a real server: password, a browser played by a thread |
// |              and sessions that end.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../support/FleetPeople.h"
#include "SessionQuickLasting.h"
#include "updraft/fleet_forms/SessionController.h"

#include <QSettings>

#include <thread>

using namespace updraft;
using namespace updraft::fleet_ui;

struct SessionQuickWorld : test::FleetPeople
{
    SessionQuickLasting kept;
    QStringList said;
    std::vector<QUrl> opened;
    std::thread browser;

    explicit SessionQuickWorld(const std::function<void(test::AccountsServer&)>& setUp = {});

    ~SessionQuickWorld()
    {
        if (browser.joinable())
        {
            browser.join();
        }
    }

    // `follow`: somebody signs in there.
    void useBrowser(bool follow);

    static void browse(const std::string& url); // two steps: the provider's page, then back to the listener

    SignInModel* approving() const { return desk()->signIn(); }

    void ask(const QUrl& server) const
    {
        core.session()->askToSignIn(server);
        UPDRAFT_TRY(test::QuickLook::item(w(), "password"), 5000);
        test::Wait::wait(60);
    }

    void again(const QString& user) const; // in the sheet that is open

    void end(const std::string& user); // as an admin would, or the clock

    std::size_t rules() { return s.call("GET", "/admin/rules", s.anAdmin()).body["rules"].size(); }

    static QJsonArray rule();

    bool told(const QString& part) const
    {
        const auto matches = [&](const QString& t)
        {
            return t.contains(part);
        };

        return std::ranges::any_of(said, matches);
    }

    QString problem() const { return test::QuickLook::text(w(), "signInProblem"); }
};
