#include "JoiningQuickBench.h"

#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "support/TestMachines.h"
#include "support/ThisComputer.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/keys/KeyRing.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::fleet_ui;

JoiningQuickBench::JoiningQuickBench(const std::string& user, accounts::Role role, bool admitted)
{
    oldClientsPort = 0;
    open();

    if (admitted)
    {
        admit();
    }

    publishFleet();

    s->add(user, role);

    const std::string secret = s->enroll(s->token(user));

    s->clock += 30;
    test::ThisComputer::know(fleet);

    std::string why;

    REQUIRE_MESSAGE(keys::KnownFleet::shared().take(*base::Fs::readFile(updates + "/trust.json", 1 << 20),
                                                    *base::Fs::readFile(updates + "/trust.json.sig", 1 << 20),
                                                    &why) != Trust::Taken::Refused,
                    why);
    keys::KeyRing::use(std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    REQUIRE_MESSAGE(keys::KeyRing::shared().add(sam, &why), why);
    core.session()->setStore(&store);

    const auto browser = [](const QUrl&)
    {
        return false;
    };

    core.session()->setBrowser(browser);
    made = std::make_unique<FleetWindow>(&core);
    made->show();
    UPDRAFT_TRY(w()->isActive(), 5000);
    core.session()->askToSignIn(QUrl(q(s->base())));
    UPDRAFT_TRY(shown("password"), 5000);
    test::Wait::wait(60);
    type("user", q(user));
    type("password", test::AccountsServer::kPassword);
    click("yes");
    UPDRAFT_TRY(shown("code"), 10000);
    test::Wait::wait(60);
    type("code", q(s->code(secret)));
    click("yes");
    UPDRAFT_TRY(client.connected(), 10000);
    UPDRAFT_TRY(!shown("code"), 5000);
    desk()->setPlace(ConsoleDesk::Machines);
}

void JoiningQuickBench::type(const QString& field, const QString& text) const
{
    QQuickItem* item = test::QuickLook::item(w(), field);

    REQUIRE_MESSAGE(item, qPrintable(field));
    item->forceActiveFocus();
    QTest::keyClick(w(), Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(w(), Qt::Key_Backspace);

    for (const QChar c : text)
    {
        QTest::keyClick(w(), c.toLatin1());
    }

    test::QuickLook::settle();
}

bool JoiningQuickBench::has(const QString& name) const
{
    for (const QQuickItem* i = w()->activeFocusItem(); i; i = i->parentItem())
    {
        if (i->objectName() == name)
        {
            return true;
        }
    }

    return false;
}

int JoiningQuickBench::join(const std::string& id, const std::string& code)
{
    const auto parsedCode = *EnrollCode::parse(code, nullptr);
    const auto pair = base::Crypto::generateKeyPair();
    const auto answer = s->call("POST", "/v1/enroll", "none",
                                base::Json()
                                    .set("code", base::Crypto::toBase64(parsedCode.open()))
                                    .set("statement", MachineKey::make(id, pair.secretKey))
                                    .set("check", EnrollCode::check(parsedCode.secret(), id, pair.publicKey)));

    if (answer.status == 200)
    {
        machines[id] = pair;
    }

    return answer.status;
}

void JoiningQuickBench::stranger(const std::string& id)
{
    const auto other =
        *EnrollCode::from(base::Crypto::randomBytes(EnrollCode::kHalf), base::Crypto::generateKeyPair().secretKey);

    REQUIRE(
        post("/admin/enrollment/codes", base::Json()
                                            .set("hash", other.hash())
                                            .set("uses", 1)
                                            .set("until", base::Time::toIso(base::Time::now() + std::chrono::hours(1))))
            .status == 200);
    REQUIRE(join(id, other.text()) == 200);
}

base::Json JoiningQuickBench::report(const std::string& id, const std::string& label, const base::Json& seen,
                                     const base::Json& more)
{
    base::Json all = base::Json::Array{};
    base::Json groups = base::Json(base::Json::Array{ "kiosks" });

    all.push(base::Json()
                 .set("type", "telemetry")
                 .set("machine", id)
                 .set("platform", "linux-x86_64")
                 .set("agent", "1.0.0")
                 .set("label", label)
                 .set("facts", base::Json().set("agent.version", "1.0.0"))
                 .set("host_groups", groups));

    if (more.isObject())
    {
        all.push(more);
    }

    const std::string body = base::Json()
                                 .set("machine", id)
                                 .set("host_groups", groups)
                                 .set("settings_seen", seen)
                                 .set("reports", all)
                                 .dump();
    MachineProof proof;
    proof.machine = id;
    proof.run = "00000000000000aa";
    proof.counter = ++counter;
    std::string realm;

    const auto readRealm = [&]
    {
        realm = test::TestMachines::registerOf(s->server()).realm();
    };

    s->server().exclusively(readRealm);

    io::HttpRequest request;
    request.method = "POST";
    request.url = s->base() + "/v1/report";
    request.body = body;

    request.setHeader("Content-Type", "application/json");
    request.setHeader("Authorization", proof.header({ "POST", "/v1/report", body }, realm, machines.at(id).secretKey));

    const auto result = test::Fetch::run(std::move(request));

    REQUIRE_MESSAGE(result.status == 200, result.body);
    return base::Json::parse(result.body).value_or(base::Json());
}

std::string JoiningQuickBench::newCode(int uses)
{
    std::string code;

    const auto done = [&](const QString& c, const QString& why)
    {
        REQUIRE_MESSAGE(why.isEmpty(), qPrintable(why));
        code = c.toStdString();
    };

    core.joinDesk()->newCode({ uses, 7, "Front desk" }, done);
    UPDRAFT_TRY(!code.empty(), 10000);
    return code;
}

void JoiningQuickBench::two()
{
    const std::string code = newCode(2);

    REQUIRE((join(kLobby, code) == 200 && join(kHall, code) == 200));
    report(kLobby, "Lobby");
    report(kHall, "Hall");
    reload();
    UPDRAFT_TRY(core.joinDesk()->machines().size() == 2 && nameOf(kLobby) == "Lobby" && nameOf(kHall) == "Hall", 10000);
}

void JoiningQuickBench::change(const QString& path, const std::function<void(SettingForm*)>& fill) const
{
    settings()->choose(path);
    UPDRAFT_COMPARE(settings()->whyNotChange(), QString());
    settings()->change();
    fill(settings()->form());
    REQUIRE_MESSAGE(settings()->form()->whyNot().isEmpty(), qPrintable(path + ": " + settings()->form()->whyNot()));
    settings()->form()->save();
    UPDRAFT_TRY_MESSAGE(cell(settings()->settings(), path, "own").toBool() && !shown("settingSheet"),
                        qPrintable(path + settings()->form()->refused()), 10000);
}
