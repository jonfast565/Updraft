// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptWorld.h                                                                       |
// | Description: The console on a real server with two vouched machines and a key in memory, where   |
// |              the script suites start.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The Qt Quick console on a real in-process fleet server, with two machines somebody vouched for and a key in memory:
// what the suites about scripts, their output and results start from.
#include "../support/FleetServerTest.h"
#include "../support/Me.h"
#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "FleetServer.h"
#include "support/AdminSession.h"
#include "support/Fetch.h"
#include "support/SealedScripts.h"
#include "support/Test.h"
#include "support/TestAdmin.h"
#include "support/Vouching.h"
#include "support/Wait.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/console_core/CommandSender.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/RolloutPlans.h"
#include "updraft/console_core/ScriptDesk.h"
#include "updraft/fleet_forms/PrivateScripts.h"
#include "updraft/fleet_ui/FleetWindow.h"

#include <QTemporaryDir>

#include <map>

namespace updraft::test
{

struct ScriptWorld
{
    using Json = base::Json;
    static constexpr const char* kMac = "0123456789abcdef";
    static constexpr const char* kPc = "fedcba9876543210";
    QTemporaryDir dir;
    Me me;
    const base::Crypto::KeyPair& pair = me.who.pair;
    base::Crypto::KeyPair stranger = base::Crypto::generateKeyPair();
    std::unique_ptr<FleetServer> owned; // reset: it is gone
    FleetServer& server;
    fleet_ui::QtFleetClient client;
    fleet_ui::ConsoleCore core{ &client };
    std::unique_ptr<fleet_ui::RolloutPlans> plans;
    std::unique_ptr<fleet_ui::FleetWindow> made;
    QStringList said; // the notices
    std::int64_t serial = 0;
    std::map<std::pair<std::string, std::string>, SealedScripts::Ran>
        scripts; // what a machine prints for a script, by command and machine

    static FleetServer::Options options()
    {
        FleetServer::Options currentOptions;

        return currentOptions;
    }

    explicit ScriptWorld(const FleetServer::Options& o = options(), bool saveKey = true)
        : owned(std::make_unique<FleetServer>(o)),
          server(*owned)
    {
        if (saveKey)
        {
            me.saveKey();
        }
        else
        {
            noSavedKey();
        }

        QString err;

        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        REQUIRE(base::Fs::writeFileAtomic(path("publisher.key"), base::Crypto::toBase64(pair.secretKey)));
        machine(kMac, "macos-arm64", "Build Mac", "lab");
        machine(kPc, "windows-x64", "Front desk", "office");

        for (const auto& [id, name] : { std::pair{ kMac, "Build Mac" }, { kPc, "Front desk" } })
        {
            Vouching::by(me.fleet, me.who, server, id, name);
        }

        core.scriptDesk()->setDraftsDir(dir.filePath("drafts"));

        const auto onNotice = [this](const QString& text)
        {
            if (!text.isEmpty())
            {
                said << text;
            }
        };

        QObject::connect(&core, &fleet_ui::ConsoleCore::notice, &core, onNotice);
        REQUIRE(client.setSession(QUrl(base()), ::updraft::test::AdminSession::get()).isEmpty());
        plans = std::make_unique<fleet_ui::RolloutPlans>(&client, dir.filePath("plans"));
        made = std::make_unique<fleet_ui::FleetWindow>(&core);
        made->desk()->setRolloutPlans(plans.get());
        made->show();
        client.refresh();
        UPDRAFT_TRY_COMPARE(int(client.machines().size()), 2, 10000);
        UPDRAFT_TRY(core.privateScripts()->offer({ false, {}, { kMac, kPc } }, false).problem.isEmpty(),
                    10000); // who vouched for what is here
        UPDRAFT_TRY(w()->isActive(), 5000);
    }

    static void noSavedKey()
    {
        keys::KeyRing::use(
            std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    QQuickWindow* w() const { return made->window(); }

    fleet_ui::ConsoleDesk* desk() const { return made->desk(); }

    std::string path(const char* name) const { return dir.filePath(name).toStdString(); }

    QString base() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.port()); }

    void report(const Json& entry) const
    {
        Json list = Json::Array{};

        list.push(entry);

        const auto result =
            Fetch::run("POST", base().toStdString() + "/v1/report", "", Json().set("reports", std::move(list)).dump());

        REQUIRE_MESSAGE((*Json::parse(result.body))["accepted"].asInt() == 1, result.body);
    }

    void machine(const std::string& id, const std::string& platform, const std::string& label,
                 const std::string& group) const
    {
        report(*Json::parse(R"({"type":"telemetry","machine":")" + id + R"(","platform":")" + platform +
                            R"(","agent":"1.2.0","label":")" + label + R"(","host_groups":[")" + group +
                            R"("],"facts":{}})"));
    }

    static Json entry(const char* type, const std::string& command, const std::string& machine)
    {
        return Json().set("type", type).set("machine", machine).set("command", command);
    }

    void state(const std::string& command, const std::string& machine, const char* outcome, const char* code) const
    {
        report(entry("command_result", command, machine).set("outcome", outcome).set("code", code));
    }

    void output(const std::string& command, const std::string& machine, int seq, const char* stream,
                const std::string& data)
    {
        const auto it = scripts.find({ command, machine });
        if (it != scripts.end())
        {
            return report(it->second.says(stream, data));
        }

        report(entry("command_output", command, machine).set("seq", seq).set("stream", stream).set("data", data));
    }

    void finish(const std::string& command, const std::string& machine, int exitCode,
                const Json& checks = Json(Json::Array{}))
    {
        if (const auto it = scripts.find({ command, machine }); it != scripts.end())
        {
            report(it->second.ends(exitCode == 0 ? "applied" : "failed"));
        }

        report(entry("command_result", command, machine)
                   .set("outcome", exitCode == 0 ? "applied" : "failed")
                   .set("code", exitCode == 0 ? "" : "exit")
                   .set("final", true)
                   .set("exit_code", exitCode)
                   .set("timed_out", false)
                   .set("bytes", 40)
                   .set("truncated", false)
                   .set("checks", checks));
    }

    fleet::Command command(fleet::CommandAction action, const std::string& machine)
    {
        fleet::Command currentCommand;
        currentCommand.serial = ++serial;
        currentCommand.id = "cmd-" + std::to_string(serial);
        currentCommand.issued = base::Time::now() - std::chrono::minutes(1);
        currentCommand.expires = base::Time::now() + std::chrono::hours(1);
        currentCommand.action = action;
        currentCommand.account = me.who.id();

        if (machine.empty())
        {
            currentCommand.allMachines = true;
        }
        else
        {
            currentCommand.machines = { machine };
        }

        return currentCommand;
    }

    fleet::Command script(const std::string& interpreter, const std::string& body, const std::string& machine = kMac)
    {
        fleet::Command currentCommand = command(fleet::CommandAction::RunScript, machine);
        currentCommand.script.interpreter = interpreter;
        currentCommand.script.body = body;

        return currentCommand;
    }

    // Reaches the server without this console having signed it.
    std::string quietly(fleet::Command c)
    {
        if (c.action == fleet::CommandAction::RunScript)
        {
            std::vector<SealedScripts::Machine> to;

            for (const std::string id : { kMac, kPc })
            {
                if (c.allMachines || c.machines.front() == id || c.machines.back() == id)
                {
                    to.push_back({ id, TestMachines::keyOf(server, id) });
                }
            }

            c = SealedScripts::of(c, to, pair.secretKey);
            ran(c);
        }

        const auto result = Fetch::run("POST", base().toStdString() + "/admin/commands",
                                       ::updraft::test::TestAdmin::kToken, Operators::sign(c, me.who));

        REQUIRE_MESSAGE(result.status == 200, result.body);
        return c.id;
    }

    // From here on, what these machines print for it is signed by them and sealed to whoever sent it.
    void ran(const fleet::Command& c)
    {
        for (const std::string id : { kMac, kPc })
        {
            if (!c.allMachines && c.machines.front() != id && c.machines.back() != id)
            {
                continue;
            }

            scripts[{ c.id, id }] =
            {
                c.id,
                id,
                TestMachines::secretOf(server, id),
                {
                    pair.publicKey
                },
                0
            };
        }
    }

    int sent() const
    {
        return int(Json::parse(Fetch::run("GET", base().toStdString() + "/admin/commands",
                                          ::updraft::test::TestAdmin::kToken, "")
                                   .body)
                       ->operator[]("commands")
                       .size());
    }

    std::string fromHere(const fleet::Command& c)
    {
        bool sent = false;

        const auto done = [&sent](bool ok, const QString& why)
        {
            REQUIRE_MESSAGE(ok, qPrintable(why));
            sent = true;
        };

        core.sender()->sendCommand(
            c, keys::KeyRef::file(path("publisher.key")), done,
            { false, core.privateScripts()->offer({ c.allMachines, c.hostGroups, c.machines }, false).ids });
        UPDRAFT_TRY(sent, 10000);

        if (c.action == fleet::CommandAction::RunScript)
        {
            ran(c);
        }

        return c.id;
    }

    void type(const QString& field, const QString& text) const { type(w(), field, text); }

    static void type(QQuickWindow* in, const QString& field, const QString& text)
    {
        QQuickItem* item = QuickLook::item(in, field);

        REQUIRE_MESSAGE(item, qPrintable(field));
        item->forceActiveFocus();
        QTest::keyClick(in, Qt::Key_A, Qt::ControlModifier);

        for (const QChar c : text)
        {
            QTest::keyClick(in, c.toLatin1());
        }

        QuickLook::settle();
    }

    void look(const QString& name) const { look(w(), name); }

    static void look(QQuickWindow* in, const QString& name)
    {
        Wait::wait(60);
        UPDRAFT_COMPARE(QuickLook::unnamed(in), QString());
        QuickLook::snapBoth(in, name);
    }
};

} // namespace updraft::test
