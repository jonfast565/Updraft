// +--------------------------------------------------------------------------------------------------+
// | File:        JoiningQuickBench.h                                                                 |
// | Description: Sam, who may let machines in and sign protected settings, at a console signed in as |
// |              the admin.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../fleet_server/ApprovalBench.h"
#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "support/ThisComputer.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/keys/KeyRing.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QVariant>

using namespace updraft;
using namespace updraft::fleet_ui;

// Sam, who may let machines in and sign protected settings, at a console signed in as the admin.
struct JoiningQuickBench : test::ApprovalBench
{
    static inline const std::string kLobby = std::string(32, 'a');
    static inline const std::string kHall = std::string(32, 'b');

    static QString q(const std::string& s) { return QString::fromStdString(s); }

    std::string sam = fleet.person("sam", { "enroll", "protected-settings" }, "Sam");
    QTemporaryDir files;
    secret_store::MemoryStore store;
    QtFleetClient client;
    ConsoleCore core{ &client };
    std::unique_ptr<FleetWindow> made;
    std::map<std::string, base::Crypto::KeyPair> machines;
    std::int64_t counter = 0;

    // Without `admitted` the server still waits for its certificate.
    explicit JoiningQuickBench(const std::string& user = "olaf", accounts::Role role = accounts::Role::Admin,
                               bool admitted = true);

    ~JoiningQuickBench()
    {
        made.reset();
        keys::KeyRing::use(
            std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        test::ThisComputer::forget();
    }

    QQuickWindow* w() const { return made->window(); }

    ConsoleDesk* desk() const { return made->desk(); }

    JoiningDesk* joining() const { return desk()->joining(); }

    MachineSettingsDesk* settings() const { return desk()->machineSettings(); }

    bool shown(const QString& name) const { return test::QuickLook::item(w(), name) != nullptr; }

    QString text(const QString& name) const { return test::QuickLook::text(w(), name); }

    bool on(const QString& name) const { return test::QuickLook::enabled(w(), name); }

    void click(const QString& name) const
    {
        UPDRAFT_TRY_MESSAGE(on(name), qPrintable(name), 5000);
        test::Wait::wait(60);
        REQUIRE_MESSAGE(test::QuickLook::click(w(), name), qPrintable(name));
    }

    void type(const QString& field, const QString& text) const;

    void key(Qt::Key k, Qt::KeyboardModifiers how = {}) const
    {
        QTest::keyClick(w(), k, how);
        test::QuickLook::settle();
    }

    // The keyboard is on it, or on a row in it.
    bool has(const QString& name) const;

    QString focus() const { return w()->activeFocusItem() ? w()->activeFocusItem()->objectName() : QString(); }

    // Tab until that control has the keyboard.
    bool reach(const QString& name) const
    {
        for (int i = 0; i < 60 && !has(name); ++i)
        {
            key(Qt::Key_Tab);
        }

        return has(name);
    }

    void look(const QString& name) const
    {
        test::Wait::wait(60);
        UPDRAFT_COMPARE(test::QuickLook::unnamed(w()), QString());
        test::QuickLook::snapBoth(w(), name);
    }

    int join(const std::string& id, const std::string& code);

    // Under a code of somebody else: the console can't tell whose machine that is.
    void stranger(const std::string& id);

    base::Json report(const std::string& id, const std::string& label,
                      const base::Json& seen = base::Json(base::Json::Object{}), const base::Json& more = {});

    // Sam's code, as the desk makes it.
    std::string newCode(int uses);

    // Lobby and Hall, both with Sam's code, called so.
    void two();

    void reload()
    {
        client.refresh();
        core.joinDesk()->load();
    }

    QString nameOf(const std::string& id) const { return core.joinDesk()->nameOf(q(id)); }

    QString standing(const std::string& id) const
    {
        const auto* found = core.joinDesk()->find(q(id));

        return found ? core.joinDesk()->standing(*found) : QString();
    }

    void choose(const std::string& id) const
    {
        joining()->choose("machine:" + q(id));
        test::QuickLook::settle();
    }

    static QVariant cell(RowsModel* rows, const QString& key, const QString& role)
    {
        const int row = rows->rowOf(key);

        return row < 0 ? QVariant() : rows->rows()[row].value(role);
    }

    QString setting(const char* path, const char* role) const
    {
        return cell(settings()->settings(), path, role).toString();
    }

    // One setting as somebody changes it, without the window.
    void change(const QString& path, const std::function<void(SettingForm*)>& fill) const;
};
