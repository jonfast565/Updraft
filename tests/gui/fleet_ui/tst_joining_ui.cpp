// Machines that join, and the settings the fleet makes for them, in the console (offscreen) against a real in-process fleet server that signs.
// UPDRAFT_SCREENSHOTS=<dir> also saves the pages in light and dark mode.
#include "../../fleet_server/SigningBench.h"
#include "../support/Snap.h"
#include "TestMachines.h"
#include "ThisComputer.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/fleet_ui/SettingEditor.h"
#include "updraft/fleet_ui/SettingName.h"
#include "updraft/fleet_ui/SignInDialog.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/lite/Config.h"

#include <QApplication>
#include <QComboBox>
#include <QHeaderView>
#include <QPlainTextEdit>
#include <QTemporaryDir>
#include <QTest>

#include "QtTestUtil.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using accounts::Role;
using base::Crypto;
using base::Json;
using base::Time;
using keys::KeyRing;
using test::AccountsServer;
using Place = FleetSettings::Place;

namespace {
void look(QWidget *w, const QString &name)
{
    for (auto *b : w->findChildren<QAbstractButton *>()) if (b->isVisibleTo(w)) REQUIRE_MESSAGE(!(b->accessibleName() + b->text()).trimmed().isEmpty(), qPrintable(name + ": a button without a name"));
    for (auto *e : w->findChildren<QLineEdit *>()) if (e->isVisibleTo(w) && !e->accessibleName().size()) REQUIRE_MESSAGE(e->objectName().startsWith("qt_"), qPrintable(name + ": a field without a name"));
    for (auto *t : w->findChildren<QAbstractItemView *>())
        if (t->isVisibleTo(w) && !qobject_cast<QHeaderView *>(t) && qstrcmp(t->metaObject()->className(), "QComboBoxListView") != 0) REQUIRE_MESSAGE(!t->accessibleName().isEmpty(), qPrintable(name + ": a table without a name"));
    test::snap(w, name + "-light");
    const QPalette light = qApp->palette();
    QPalette dark;
    const std::pair<QPalette::ColorRole, QColor> colors[] = {{QPalette::Window, "#1e1e1e"}, {QPalette::WindowText, "#efefef"}, {QPalette::Base, "#191919"}, {QPalette::Text, "#efefef"},
                                                            {QPalette::Button, "#2a2a2a"}, {QPalette::ButtonText, "#efefef"}, {QPalette::Highlight, "#338ced"}, {QPalette::PlaceholderText, "#9c9c9c"}};
    for (const auto &[role, color] : colors) dark.setColor(role, color);
    qApp->setPalette(dark);
    test::snap(w, name + "-dark");
    qApp->setPalette(light);
}

// Sam, who may let machines in and sign protected settings, at a console signed in as the admin.
struct Bench : test::SigningBench {
    std::string sam = fleet.person("sam", {"enrol", "protected-settings"}, "Sam"), secondFactor;
    QTemporaryDir files;
    QtFleetClient client;
    std::unique_ptr<ConsoleWindow> w;
    std::map<std::string, Crypto::KeyPair> machines;
    std::int64_t counter = 0;

    Bench()
    {
        oldClientsPort = 0;
        open();
        admit();
        publishFleet();
        s->add("olaf", Role::Admin);
        secondFactor = s->enrol(s->token("olaf"));
        s->clock += 30;
        test::ThisComputer::know(fleet);
        std::string why;
        REQUIRE_MESSAGE(keys::KnownFleet::shared().take(*base::Fs::readFile(updates + "/trust.json", 1 << 20), *base::Fs::readFile(updates + "/trust.json.sig", 1 << 20), &why) != Trust::Taken::Refused, why);
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        REQUIRE_MESSAGE(KeyRing::shared().add(sam, &why), why);
        w = std::make_unique<ConsoleWindow>(&client);
        w->publishing()->setCopies(files.filePath("policies"));
        w->resize(1100, 760);
        w->show();
        w->session()->askToSignIn(QUrl(QString::fromStdString(s->base())));
        SignInDialog *d = w->session()->dialog();
        d->userEdit()->setText("olaf");
        d->passwordEdit()->setText(AccountsServer::kPassword);
        d->signInButton()->click();
        UPDRAFT_TRY(d->step() == SignInDialog::Code, 5000);
        d->codeEdit()->setText(QString::fromStdString(s->code(secondFactor)));
        d->codeButton()->click();
        UPDRAFT_TRY(client.connected(), 10000);
    }
    ~Bench()
    {
        w.reset();
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        test::ThisComputer::forget();
    }
    JoiningPanel &joining() { return *w->joining(); }
    FleetSettingsPanel &settings() { return *w->machineSettings(); }
    void show(QWidget *tab)
    {
        w->showPage(ConsoleWindow::MachinesIdx);
        w->machineTabs()->setCurrentWidget(tab);
    }
    // A machine as an agent does it, with a code from a dialog.
    int join(const std::string &id, const std::string &code)
    {
        const auto c = *EnrolCode::parse(code, nullptr);
        const auto pair = Crypto::generateKeyPair();
        const auto a = s->call("POST", "/v1/enrol", "none", Json().set("code", Crypto::toBase64(c.open())).set("statement", MachineKey::make(id, pair.secretKey)).set("check", EnrolCode::check(c.secret(), id, pair.publicKey)));
        if (a.status == 200) machines[id] = pair;
        return a.status;
    }
    Json report(const std::string &id, const Json &seen = {}, const std::string &label = {})
    {
        Json all = Json::Array{}, groups = Json(Json::Array{"kiosks"});
        all.push(Json().set("type", "telemetry").set("machine", id).set("platform", "linux-x86_64").set("agent", "1.0.0").set("label", label).set("facts", Json().set("agent.version", "1.0.0")).set("host_groups", groups));
        const std::string body = Json().set("machine", id).set("host_groups", groups).set("settings_seen", seen.isNull() ? Json(Json::Object{}) : seen).set("reports", all).dump();
        MachineProof p;
        p.machine = id;
        p.run = "00000000000000aa";
        p.counter = ++counter;   // one run for each machine
        std::string realm;
        s->server().exclusively([&] { realm = test::TestMachines::registerOf(s->server()).realm(); });
        io::HttpRequest r;
        r.method = "POST";
        r.url = s->base() + "/v1/report";
        r.body = body;
        r.setHeader("Content-Type", "application/json");
        r.setHeader("Authorization", p.header({"POST", "/v1/report", body}, realm, machines.at(id).secretKey));
        const auto a = test::Fetch::run(std::move(r));
        REQUIRE_MESSAGE(a.status == 200, a.body);
        return Json::parse(a.body).value_or(Json());
    }
    QString newCode(bool old = false, int uses = 1)
    {
        JoinDesk *desk = w->findChild<JoinDesk *>();
        NewCodeDialog d(desk, w.get());
        d.nameEdit()->setText("Front desk");
        d.usesBox()->setValue(uses);
        d.oldBox()->setChecked(old);
        d.makeButton()->click();
        UPDRAFT_TRY(!d.codeEdit()->text().isEmpty(), 10000);
        return d.codeEdit()->text();
    }
    static QString stateOf(const QTableWidget *t, const QString &id)
    {
        for (int r = 0; r < t->rowCount(); ++r) if (t->item(r, 0)->data(Qt::UserRole).toString() == id) return t->item(r, 2)->text();
        return {};
    }
    static void select(QTableWidget *t, const QString &id)
    {
        for (int r = 0; r < t->rowCount(); ++r) if (t->item(r, 0)->data(Qt::UserRole).toString() == id) t->selectRow(r);
    }
    // One setting of the layer that is shown, as somebody changes it.
    void change(const QString &path, const Json &value)
    {
        settings().askValue = [value](const SettingsSchema::Entry &, const Json &, const QString &) { return std::optional(value); };
        settings().table()->clearSelection();
        settings().row(path)->setSelected(true);
        settings().changeButton()->click();
        const auto *e = SettingsSchema::find(path.toStdString());
        UPDRAFT_TRY(settings().row(path)->text(FleetSettingsPanel::Here) == SettingName::value(*e, value), 10000);
    }
};
const std::string kLobby(32, 'a'), kHall(32, 'b');
} // namespace

class TstJoiningUi {
public:
    void machinesJoinAndAreVouchedFor()
    {
        Bench b;
        b.show(&b.joining());
        const std::string code = b.newCode(false, 2).toStdString();
        UPDRAFT_TRY(b.joining().codes()->rowCount() == 1, 10000);
        UPDRAFT_COMPARE(b.joining().codes()->item(0, 1)->text(), QString("0 of 2"));
        REQUIRE((b.join(kLobby, code) == 200 && b.join(kHall, code) == 200 && b.join(std::string(32, 'c'), code) == 403));
        b.report(kLobby, {}, "Lobby");
        b.client.refresh();
        b.w->findChild<JoinDesk *>()->load();
        UPDRAFT_TRY(b.joining().machines()->rowCount() == 2, 10000);
        UPDRAFT_TRY(b.w->findChild<JoinDesk *>()->nameOf(QString::fromStdString(kLobby)) == "Lobby", 10000);
        UPDRAFT_COMPARE(Bench::stateOf(b.joining().machines(), QString::fromStdString(kLobby)), QString("Joined with your code"));
        REQUIRE(b.joining().vouchAllButton()->isVisible());
        look(b.w.get(), "joining");
        b.joining().vouchAllButton()->click();
        UPDRAFT_TRY(Bench::stateOf(b.joining().machines(), QString::fromStdString(kHall)) == "Vouched for by Sam", 10000);
        REQUIRE(!b.joining().vouchAllButton()->isVisible());

        // Under another name: anybody could have swapped it, so a person says that it is right.
        const QString lobby = QString::fromStdString(kLobby);
        UPDRAFT_COMPARE(Bench::stateOf(b.joining().machines(), lobby), QString("Vouched for by Sam"));
        b.report(kLobby, {}, "Hall 2");
        b.client.refresh();
        UPDRAFT_TRY(Bench::stateOf(b.joining().machines(), lobby) == "Vouched for as “Lobby”", 10000);
        REQUIRE(!b.joining().vouchAllButton()->isVisible());         // not with one click
        look(b.w.get(), "joining-name");
        Bench::select(b.joining().machines(), lobby);
        REQUIRE(b.joining().vouchButton()->isEnabled());
        QString question;
        b.joining().askYes = [&](const QString &, const QString &text, const QString &) { question = text; return false; };
        b.joining().vouchButton()->click();
        REQUIRE_MESSAGE(question.startsWith("“Hall 2”, until now “Lobby”"), qPrintable(question));
        UPDRAFT_COMPARE(Bench::stateOf(b.joining().machines(), lobby), QString("Vouched for as “Lobby”"));
        b.joining().askYes = [&](const QString &, const QString &, const QString &) { return true; };
        b.joining().vouchButton()->click();
        UPDRAFT_TRY(Bench::stateOf(b.joining().machines(), lobby) == "Vouched for by Sam", 10000);

        // Shut out, let in, and joining again: asked first, and "no" changes nothing.
        const QString id = QString::fromStdString(kHall);
        int asked = 0;
        bool yes = false;
        b.joining().askYes = [&](const QString &, const QString &, const QString &) { ++asked; return yes; };
        Bench::select(b.joining().machines(), id);
        b.joining().shutButton()->click();
        REQUIRE((asked == 1 && Bench::stateOf(b.joining().machines(), id) == "Vouched for by Sam"));
        yes = true;
        b.joining().shutButton()->click();
        UPDRAFT_TRY(Bench::stateOf(b.joining().machines(), id) == "Shut out", 10000);
        UPDRAFT_COMPARE(b.joining().shutButton()->text(), QString("Let in"));
        b.joining().shutButton()->click();
        UPDRAFT_TRY(Bench::stateOf(b.joining().machines(), id) == "Vouched for by Sam", 10000);
        b.joining().againButton()->click();
        UPDRAFT_TRY(Bench::stateOf(b.joining().machines(), id) == "May join again", 10000);
    }

    // Somebody else's code: the console can't know, so a person compares.
    void aStrangersMachineIsComparedFirst()
    {
        Bench b;
        const auto other = *EnrolCode::from(Crypto::randomBytes(EnrolCode::kHalf), Crypto::generateKeyPair().secretKey);
        REQUIRE(b.post("/admin/enrolment/codes", Json().set("hash", other.hash()).set("uses", 1).set("until", Time::toIso(Time::now() + std::chrono::hours(1)))).status == 200);
        REQUIRE(b.join(kLobby, other.text()) == 200);
        b.show(&b.joining());
        const QString id = QString::fromStdString(kLobby);
        UPDRAFT_TRY(Bench::stateOf(b.joining().machines(), id) == "Not vouched for", 10000);
        REQUIRE(!b.joining().vouchAllButton()->isVisible());
        Bench::select(b.joining().machines(), id);
        b.joining().askText = [](const QString &, const QString &) { return QStringLiteral("not it"); };
        b.joining().vouchButton()->click();
        REQUIRE(b.joining().result()->text().contains("not the fingerprint"));
        b.joining().askText = [&](const QString &, const QString &) { return QString::fromStdString(KeyFingerprint::of(b.machines.at(kLobby).publicKey)); };
        b.joining().vouchButton()->click();
        UPDRAFT_TRY(Bench::stateOf(b.joining().machines(), id) == "Vouched for by Sam", 10000);
    }

    void aCodeComesWithItsSettingsFile()
    {
        Bench b;
        b.show(&b.joining());
        UPDRAFT_TRY(b.w->findChild<JoinDesk *>()->oldPort() > 0, 10000);
        for (const bool old : {false, true}) {
            NewCodeDialog d(b.w->findChild<JoinDesk *>(), b.w.get());
            d.show();
            look(&d, old ? "new-code-old" : "new-code");
            d.oldBox()->setChecked(old);
            REQUIRE(d.usesBox()->isEnabled() == !old);
            d.makeButton()->click();
            UPDRAFT_TRY(!d.codeEdit()->text().isEmpty(), 10000);
            const QString file = b.files.filePath(old ? "config.jsn" : "agent.json");
            d.askFile = [&](const QString &suggestion) { REQUIRE(file.endsWith(suggestion)); return file; };
            d.saveButton()->click();
            const std::string text = base::Fs::readFile(file.toStdString(), 1 << 20).value();
            std::string why;
            look(&d, old ? "new-code-old-made" : "new-code-made");
            if (old) {
                const auto c = lite::Config::fromJson(text, lite::Paths(lite::Paths::Style::Windows), &why);
                REQUIRE_MESSAGE(c, why);
                REQUIRE((c->enrolCode == d.codeEdit()->text().toStdString() && c->report.server->text() == "http://127.0.0.1:" + std::to_string(b.s->server().oldClientsPort())));
            } else {
                REQUIRE(d.commandEdit()->text().contains(d.codeEdit()->text()));
                const Json o = *Json::parse(text);
                UPDRAFT_COMPARE(o["report"]["url"].asString(), b.s->base() + "/v1/report");
                UPDRAFT_COMPARE(o["enrol_code"].asString(), d.codeEdit()->text().toStdString());
            }
        }
    }

    void settingsInLayers()
    {
        Bench b;
        const std::string code = b.newCode(false, 2).toStdString();
        REQUIRE((b.join(kLobby, code) == 200 && b.join(kHall, code) == 200));
        b.report(kLobby, {}, "Lobby");
        b.report(kHall, {}, "Hall");
        b.client.refresh();
        UPDRAFT_TRY(b.client.machines().size() == 2, 10000);
        b.show(&b.settings());
        b.change("check_interval_minutes", 30);
        b.settings().open({"group", "kiosks"});
        b.change("terminal.enabled", false);
        b.settings().open({"group", "lab"});
        b.change("terminal.enabled", true);
        REQUIRE((b.settings().upButton()->isEnabled() && !b.settings().downButton()->isEnabled()));
        b.settings().upButton()->click();
        UPDRAFT_TRY(b.settings().downButton()->isEnabled(), 10000);

        // The machine takes them with its next report, and says what it did.
        const Json got = b.report(kLobby)["settings"];
        REQUIRE(got.size() == 1);
        const Json file = *Json::parse(got[0]["file"].asString());
        b.report(kLobby, Json().set("everyday", file["serial"]).set("protected", 0).set("locks", Json(Json::Array{"terminal"})).set("ignored", Json(Json::Array{"check_interval_minutes"})), "Lobby");
        b.w->showPage(ConsoleWindow::MachinesIdx);
        b.w->machines()->selectMachine(QString::fromStdString(kLobby));
        b.w->machines()->settingsButton()->click();
        UPDRAFT_TRY(b.settings().state()->text() == "In force", 10000);
        const auto there = [&](const char *path) { return b.settings().row(path)->text(FleetSettingsPanel::There); };
        UPDRAFT_COMPARE(there("terminal.enabled"), QString("Locked there"));
        UPDRAFT_COMPARE(there("check_interval_minutes"), QString("Not possible there"));
        b.settings().open({"machine", QString::fromStdString(kHall)});
        UPDRAFT_TRY(there("check_interval_minutes") == "30 (all machines)", 10000);
        UPDRAFT_COMPARE(there("terminal.enabled"), QString("Off (group kiosks)"));
        b.change("terminal.enabled", true);
        UPDRAFT_TRY(there("terminal.enabled") == "On", 10000);
        look(b.w.get(), "machine-settings");
        b.settings().onlySetBox()->setChecked(true);
        REQUIRE((!b.settings().row("terminal.enabled")->isHidden() && b.settings().row("vms.enabled")->isHidden()));
        look(b.w.get(), "machine-settings-only-set");
        b.settings().onlySetBox()->setChecked(false);
        b.settings().search()->setText("remote desktop");
        REQUIRE((b.settings().row("terminal.enabled")->isHidden() && !b.settings().row("desktop.ask")->isHidden()));
        b.settings().search()->clear();
        b.settings().table()->clearSelection();
        b.settings().row("terminal.enabled")->setSelected(true);
        b.settings().clearButton()->click();
        UPDRAFT_TRY(b.settings().row("terminal.enabled")->text(FleetSettingsPanel::Here).isEmpty(), 10000);

        // A category counts more than all machines, and less than a group.
        const auto sorted = b.s->call("PUT", "/admin/machine-categories", b.admin, Json().set("categories", *Json::parse(R"([{"id":"site","name":"Site","values":[{"id":"berlin","name":"Berlin"}]}])")).set("revision", b.s->call("GET", "/admin/machine-categories", b.admin).body["revision"]));
        REQUIRE_MESSAGE(sorted.status == 200, sorted.text);
        REQUIRE(b.post("/admin/machine-categories/values", Json().set("machines", Json(Json::Array{Json(kHall)})).set("set", Json().set("site", "berlin"))).status == 200);
        b.w->core()->sorting()->load();
        UPDRAFT_TRY(b.w->core()->sorting()->isValue("site.berlin"), 10000);
        b.settings().open({"category", "site.berlin"});
        b.change("check_interval_minutes", 45);
        b.change("terminal.enabled", true);
        REQUIRE((!b.settings().upButton()->isEnabled() && !b.settings().downButton()->isEnabled()));   // they go in the order of the categories
        look(b.w.get(), "category-settings");
        b.settings().open({"machine", QString::fromStdString(kHall)});
        UPDRAFT_TRY(there("check_interval_minutes") == "45 (Site: Berlin)", 10000);
        UPDRAFT_COMPARE(there("terminal.enabled"), QString("Off (group kiosks)"));

        // What could run code waits until a person has read and signed it.
        b.settings().open({});
        b.change("terminal.shell", "/bin/zsh");
        UPDRAFT_TRY(b.settings().signButton()->isVisible(), 10000);
        UPDRAFT_COMPARE(b.settings().signButton()->text(), QString("Sign for 2 machines…"));
        QStringList read;
        bool yes = false;
        b.settings().askSign = [&](const FleetSettings::Waiting &all) {
            SignSettingsDialog d(all);
            d.show();
            look(&d, "sign-settings");
            for (int i = 0; i < d.lines()->count(); ++i) read << d.lines()->item(i)->text();
            return yes;
        };
        b.settings().signButton()->click();
        UPDRAFT_TRY(read.size() == 1, 10000);
        UPDRAFT_COMPARE(read[0], QString("terminal.shell: \"/bin/zsh\" (2 machines)"));
        yes = true;
        b.settings().signButton()->click();
        UPDRAFT_TRY(!b.settings().signButton()->isVisible(), 10000);
        const Json signedOnes = b.report(kHall)["settings"];
        REQUIRE(std::any_of(signedOnes.array().begin(), signedOnes.array().end(), [](const Json &o) { return base::Text::contains(o["file"].asString(), "/bin/zsh"); }));
    }

    void everySettingHasANameAndAFieldThatFits()
    {
        for (const auto &e : SettingsSchema::entries()) {
            if (e.part == SettingsSchema::Part::Software) continue;               // assigned, not set
            const auto words = SettingName::of(e.path);
            REQUIRE_MESSAGE((!words.section.isEmpty() && !words.name.isEmpty()), e.path);
            SettingDialog d(e, Json(), "All machines");
            QString why;
            const auto v = d.value(&why);
            if (e.type != SettingsSchema::Type::Object && e.type != SettingsSchema::Type::Text && e.most <= INT_MAX) REQUIRE_MESSAGE(v, e.path << ": " << why.toStdString());
            REQUIRE((v || !why.isEmpty()));
        }
        const auto &window = *SettingsSchema::find("maintenance_window");
        SettingDialog d(window, Json(), "All machines");
        auto *text = qobject_cast<QPlainTextEdit *>(d.field());
        text->setPlainText("{");
        d.okButton()->click();
        REQUIRE((d.result() != QDialog::Accepted && !d.problem()->text().isEmpty()));
        d.show();
        look(&d, "setting");
        SettingDialog groups(*SettingsSchema::find("host_groups"), Json(Json::Array{"kiosks", "lab"}), "All machines");
        QString why;
        UPDRAFT_COMPARE(groups.value(&why)->dump(), std::string(R"(["kiosks","lab"])"));
    }
};

UPDRAFT_CASE(TstJoiningUi, machinesJoinAndAreVouchedFor)
UPDRAFT_CASE(TstJoiningUi, aStrangersMachineIsComparedFirst)
UPDRAFT_CASE(TstJoiningUi, aCodeComesWithItsSettingsFile)
UPDRAFT_CASE(TstJoiningUi, settingsInLayers)
UPDRAFT_CASE(TstJoiningUi, everySettingHasANameAndAFieldThatFits)
