// The settings of an old computer in its own window: what the client shows of config.jsn, how the window changes it,
// and joining a fleet.
#include "FakeMachine.h"
#include "UpdateFolder.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/CentralSettings.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/OwnFile.h"
#include "updraft/legacy/SettingsBook.h"
#include "updraft/legacy/StateFile.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/SettingCheck.h"
#include "updraft/settings/SettingEditor.h"

using namespace updraft;
using base::Crypto;
using base::Fs;
using base::Json;
using base::Text;
using legacy::Cli;
using legacy::SettingsBook;
using legacy::OwnFile;
using test::FakeMachine;
using test::UpdateFolder;
using Control = SettingsBook::Control;
using Do = SettingsBook::Do;

class TstLegacySettings
{
    struct Computer
    {
        Computer()
        {
            u.policy(1);
            u.release("1.0.0");
            settings = u.settings();
        }

        void put() { u.put(file("config.jsn"), settings.dump()); }

        std::string file(const std::string& name) const { return u.state() + "/" + name; }

        std::string read(const std::string& name) const { return Fs::readFile(file(name), 1 << 22).value_or(""); }

        Json own() const { return Json::parse(read("config.jsn")).value_or(Json()); }

        int run(const std::vector<std::string>& args)
        {
            Cli cli(m, u.state());
            const int code = cli.run(args);

            why = cli.error();
            ini = cli.view().ini();
            book.read(read(OwnFile::kShown));
            return code;
        }

        // As a window does it.
        int hand(const char* verb, const std::string& text)
        {
            u.put(file(OwnFile::kChanges), text);

            const int code = run({ verb, file(OwnFile::kChanges), Crypto::sha256Hex(text) });

            book.ended(code, ini);
            book.read(read(OwnFile::kShown));
            return code;
        }

        int save() { return hand("settings", book.changes()); }

        void fleet(const Json& made)
        {
            legacy::StateFile file(m, u.state());
            auto loaded = file.load(&why);

            REQUIRE(loaded);

            SettingsKeeper keeper;

            keeper.offer({ SettingsSchema::Part::Everyday, 1, "m", {}, made });
            loaded->settings = keeper.dump();
            REQUIRE(file.save(*loaded, &why));
        }

        bool choose(const std::string& name)
        {
            const auto all = book.lines();
            for (std::size_t i = 0; i < all.size(); ++i)
            {
                if (all[i].name == name)
                {
                    return book.choose(int(i)), true;
                }
            }

            return false;
        }

        SettingsBook::Line line() const { return book.lines().at(std::size_t(book.chosen())); }

        bool offers(Do what) const
        {
            for (const auto& all : { book.buttons(), book.foot() })
            {
                for (const auto& b : all)
                {
                    if (b.what == what)
                    {
                        return b.can;
                    }
                }
            }

            return false;
        }

        UpdateFolder u;
        FakeMachine m;
        Json settings;
        SettingsBook book{ legacy::Charset::Name::Windows1252 };
        std::string why;
        std::string ini;
    };

public:
    void theWindowSeesWhatTheClientShows()
    {
        Computer computer;

        computer.settings.set("proxy", "http://kim:hidden-word@proxy.example.org:8080");
        computer.put();
        REQUIRE(computer.run({ "check" }) == Cli::Ok);

        const std::string shown = computer.read(OwnFile::kShown);

        REQUIRE((!Text::contains(shown, "hidden-word") && !Text::contains(computer.ini, "hidden-word")));
        REQUIRE((computer.book.lines().size() > 25 && computer.book.views().size() > 8));

        for (int i = 0; i < int(computer.book.lines().size()); ++i)
        {
            // each opens, and is left as it was
            computer.book.choose(i);

            const auto line = computer.line();

            REQUIRE_MESSAGE((!line.value.empty() && !line.from.empty() && !Text::contains(line.name, ": :")),
                            line.name);
            REQUIRE((computer.book.buttons().size() <= SettingsBook::kMostButtons &&
                     computer.book.foot().size() <= SettingsBook::kMostButtons));

            if (!computer.offers(Do::Open))
            {
                continue;
            }

            REQUIRE(computer.book.field().control == Control::Nothing);
            computer.book.press(Do::Open);
            REQUIRE(!computer.book.first());
            computer.book.press(Do::Cancel);
            REQUIRE((computer.book.first() && computer.book.chosen() == i && computer.book.waiting() == 0));
        }

        REQUIRE(computer.choose("Fleet: Root certificate"));
        REQUIRE((computer.book.buttons().empty() && Text::contains(computer.book.about(), "Fingerprint: ")));
        computer.settings.set("self_service", *Json::parse(R"({"services":["Spooler"]})")); // not on this system
        computer.put();
        REQUIRE(computer.run({ "check" }) == Cli::Failed);
        computer.book.setView(3);
        REQUIRE((computer.book.lines().empty() && computer.book.wrong() &&
                 Text::contains(computer.book.about(), "self_service.services")));
    }

    void changesAreSavedTogether()
    {
        Computer computer;

        computer.put();
        computer.run({ "check" });
        REQUIRE((computer.choose("Updates: Install") && computer.book.field().control == Control::Choice &&
                 computer.book.field().choices == std::vector<std::string>{ "By itself", "Ask first" }));
        computer.book.pick(0);
        REQUIRE((computer.line().from == "Not saved" && computer.line().value == "By itself"));
        REQUIRE((computer.choose("Scripts: Allowed") && computer.book.field().control == Control::Check));
        computer.book.check(true);
        REQUIRE(computer.choose("Scripts: Interpreters"));
        computer.book.press(Do::Open);
        REQUIRE(!computer.book.lines().empty());
        computer.book.check(true);
        computer.book.press(Do::Done);
        REQUIRE((computer.book.first() && computer.book.waiting() == 3));
        REQUIRE(computer.choose("Where updates come from: Address"));

        const std::string source = computer.book.field().text;

        computer.book.type("nonsense");
        REQUIRE((computer.book.wrong() && !computer.offers(Do::Save) && computer.book.waiting() == 3));
        computer.book.type("gopher://10.0.0.2/1/updates");
        REQUIRE((!computer.book.wrong() && computer.book.waiting() == 4));
        computer.book.type(source);
        REQUIRE((computer.book.waiting() == 3 && computer.offers(Do::Save)));
        REQUIRE(computer.own()["scripts"].isNull());
        REQUIRE_MESSAGE(computer.save() == Cli::Ok, computer.why);
        REQUIRE((computer.own()["install_mode"] == Json("auto") && computer.own()["scripts"]["enabled"] == Json(true) &&
                 computer.own()["scripts"]["interpreters"].size() == 1));
        REQUIRE((computer.book.waiting() == 0 && computer.book.about() == "Saved."));
        REQUIRE((computer.choose("Scripts: Allowed") && computer.line().from == "This computer" &&
                 computer.line().value == "On"));
        REQUIRE(computer.m.runs.size() == 1); // and it works with them at once
    }

    // What the window offers or lets one type is what the client takes.
    void whatCanBeChosenIsTaken()
    {
        Computer computer;

        computer.settings.set("report", Json().set("url", "http://192.0.2.1:8446"));
        computer.put();
        computer.run({ "status" });

        const Json rows = Json::parse(computer.read(OwnFile::kShown)).value_or(Json())["settings"]["rows"];
        std::string refused;

        const auto tries = [&](const std::string& path, const Json& v)
        {
            Json with = computer.settings;

            SettingsSchema::set(&with, path, v);

            if (std::string why; !legacy::CentralSettings::alone(with, computer.m, &why))
            {
                refused += path + " " + v.dump() + ": " + why + "\n";
            }
        };

        for (const Json& r : rows.array())
        {
            const std::string path = r["path"].asString();
            const auto& any = *settings::LocalSettings::any(path);

            const settings::SettingEditor editor(any, {}, settings::SettingsFor::OldClients);
            if (any.type == SettingsSchema::Type::Choice)
            {
                for (const std::string& o : editor.options())
                {
                    tries(path, o);
                }
            }

            if (any.type == SettingsSchema::Type::Flag)
            {
                for (const bool on : { true, false })
                {
                    tries(path, on);
                }
            }

            if (path == "scripts.interpreters")
            {
                for (const std::string& one : settings::SettingCheck::known(any))
                {
                    tries(path, Json(Json::Array{}).push(one));
                }
            }

            if (any.type != SettingsSchema::Type::Number)
            {
                continue;
            }

            for (const std::int64_t n : { any.least, any.most })
            {
                tries(path, n);
            }
        }

        UPDRAFT_COMPARE(refused, std::string());
    }

    void listsWithPartsOpenInPlace()
    {
        Computer computer;

        computer.put();
        computer.run({ "check" });
        REQUIRE((computer.choose("Updates: Products") || computer.choose("Products: Products") ||
                 computer.choose("Where updates come from: Products")));
        computer.book.press(Do::Open);
        REQUIRE((computer.book.lines().size() == 1 && computer.book.lines()[0].name == "fix"));
        computer.book.press(Do::Add);
        REQUIRE((computer.line().name == "Name" && computer.book.field().control == Control::Text));
        computer.book.press(Do::Done);
        REQUIRE((computer.book.lines().size() == 2 && !computer.offers(Do::Done) &&
                 computer.offers(Do::Cancel))); // it has no name yet
        computer.book.press(Do::Open);
        computer.book.type("word");
        REQUIRE(computer.choose("Check afterwards"));
        computer.book.press(Do::Open);

        for (const char* one : { "/bin/check", "-x", "-x" })
        {
            computer.book.type(one);
            computer.book.press(Do::Add);
        }

        computer.book.press(Do::Done);
        REQUIRE((computer.line().name == "Check afterwards" && computer.line().value == "/bin/check, -x, -x"));
        computer.book.press(Do::Done);
        computer.book.press(Do::Done);
        REQUIRE_MESSAGE(computer.book.waiting() == 1, computer.book.about());
        REQUIRE_MESSAGE(computer.save() == Cli::Ok, computer.why);
        REQUIRE((computer.own()["products"][1]["name"] == Json("word") &&
                 computer.own()["products"][1]["health_check"].size() == 3));
    }

    // A password that was typed and deleted again is the one from before, not its first letter.
    void aPasswordIsNeverShown()
    {
        Computer computer;

        computer.settings.set("proxy", "http://kim:hidden-word@proxy.example.org:8080");
        computer.put();
        computer.run({ "check" });
        REQUIRE(computer.choose("Network: Proxy"));
        computer.book.press(Do::Open);
        REQUIRE((computer.choose("Password") && computer.line().value == "Set" && computer.book.field().secret &&
                 computer.book.field().text.empty()));

        for (const char* typed : { "n", "ne", "n", "" })
        {
            computer.book.type(typed);
        }

        REQUIRE(computer.choose("Port"));
        computer.book.type("3128");
        computer.book.press(Do::Done);
        REQUIRE(!Text::contains(computer.book.changes(), "hidden-word"));
        REQUIRE_MESSAGE(computer.save() == Cli::Ok, computer.why);
        REQUIRE(computer.own()["proxy"] == Json("http://kim:hidden-word@proxy.example.org:3128"));
    }

    void theFleetsValueIsKeptAndGivenBack()
    {
        Computer computer;

        computer.m.onConnect = [](const std::string&, int, std::string* w)
        {
            *w = "no network";

            return nullptr;
        };

        computer.settings.set("report", Json().set("url", "http://192.0.2.1:8446"));
        computer.put();
        computer.run({ "check" });
        computer.fleet(*Json::parse(R"({"undo_window_hours":5,"terminal":{"enabled":true}})")); // no terminal here
        computer.run({ "check" });
        computer.book.setView(2);
        REQUIRE((computer.book.lines().size() == 1 && computer.line().value == "5" && !computer.book.field().can &&
                 Text::contains(computer.book.about(), "Set by the fleet.")));
        computer.book.press(Do::Keep);
        REQUIRE((computer.book.lines().empty() && computer.book.about() == "The fleet has set nothing here."));
        computer.book.setView(3);
        REQUIRE((computer.book.lines().size() == 1 && computer.line().value == "5"));
        computer.book.type("9");
        REQUIRE_MESSAGE(computer.save() == Cli::Ok, computer.why);
        REQUIRE((computer.own()["undo_window_hours"] == Json(9) &&
                 computer.own()["locks"][0] == Json("undo_window_hours")));
        REQUIRE((computer.book.lines().size() == 1 && computer.line().from == "Kept here"));
        computer.book.press(Do::GiveBack);
        REQUIRE_MESSAGE(computer.save() == Cli::Ok, computer.why);
        REQUIRE(computer.own()["locks"].size() == 0);
        computer.book.setView(2);
        REQUIRE((computer.book.lines().size() == 1 && computer.line().value == "5"));
    }

    void onlyWhatTheWindowMadeIsTaken()
    {
        Computer computer;

        computer.put();
        computer.run({ "check" });

        const std::string before = computer.read("config.jsn");

        REQUIRE(computer.choose("Scripts: Allowed"));
        computer.book.check(true);

        const std::string changes = computer.book.changes();

        computer.u.put(computer.file("x"), changes + " ");
        REQUIRE((computer.run({ "settings", computer.file("x"), Crypto::sha256Hex(changes) }) == Cli::NotSaved &&
                 Text::contains(computer.why, "not the ones")));
        REQUIRE(computer.run({ "settings", computer.file("none"), Crypto::sha256Hex(changes) }) == Cli::NotSaved);
        REQUIRE(computer.read("config.jsn") == before);
        REQUIRE_MESSAGE(computer.hand("settings", changes) == Cli::Ok, computer.why);
        REQUIRE((computer.hand("settings", changes) == Cli::NotSaved &&
                 Text::contains(computer.book.about(), "meanwhile"))); // made on older ones
        computer.book.onlyLooks("Only an administrator can change settings.");
        REQUIRE((computer.choose("Scripts: Allowed") && !computer.book.field().can && !computer.offers(Do::Save) &&
                 !computer.offers(Do::Join)));
        computer.book.check(false);
        REQUIRE(computer.book.waiting() == 0);
    }

    void aComputerJoinsAnotherFleet()
    {
        Computer computer;

        computer.settings.set("undo_window_hours", 7);
        computer.put();
        computer.run({ "check" });
        computer.fleet(*Json::parse(R"({"install_mode":"auto"})"));

        const auto version = [&computer]
        {
            std::string why;

            return legacy::StateFile(computer.m, computer.u.state()).load(&why);
        };

        REQUIRE(!version()->trust.empty());

        UpdateFolder other;
        const std::string code =
            EnrollCode::from(Crypto::randomBytes(EnrollCode::kHalf), Crypto::generateKeyPair().secretKey)->text();
        Json file = other.settings();

        file.set("enroll_code", code)
            .set("undo_window_hours", 1)
            .set("report", Json().set("url", "http://192.0.2.1:8446").set("commands", true));
        REQUIRE(!computer.book.joining("nonsense").problem.empty());
        REQUIRE(Text::contains(
            computer.book.joining(Json(file).set("report", Json().set("url", "https://f.example.org")).dump()).problem,
            "Old system"));

        const auto joining = computer.book.joining(file.dump());

        REQUIRE(
            (joining.problem.empty() &&
             Text::contains(joining.question, Crypto::sha256Hex(other.fleet.root.front().der()).substr(0, 4) + " ")));

        computer.m.onConnect = [](const std::string&, int, std::string* w)
        {
            *w = "no network";

            return nullptr;
        };

        REQUIRE(computer.hand("join", file.dump()) != Cli::NotSaved);
        REQUIRE(computer.book.about() == "Saved."); // though nobody answers there

        const Json now = computer.own();

        REQUIRE((now["root_certificate"] == file["root_certificate"] && now["enroll_code"] == Json(code) &&
                 now["source"] == file["source"]));
        REQUIRE((now["undo_window_hours"] == Json(7) &&
                 now["report"]["url"] == Json("http://192.0.2.1:8446"))); // its own stays
        REQUIRE((version()->settings.empty() && !version()->member.joined()));
        REQUIRE((!Text::contains(computer.read(OwnFile::kShown), code) && !Text::contains(computer.ini, code)));
    }

    // It goes by Updraft's own releases without a file, and the first change makes one that still does.
    void aComputerWithoutSettingsGetsAFile()
    {
        Computer computer;

        computer.m.https = true;

        computer.run({ "status" });
        REQUIRE(computer.own().isNull());
        REQUIRE((computer.choose("Updraft: Updates itself") && computer.line().value == "On"));
        computer.book.check(false);
        REQUIRE_MESSAGE(computer.save() != Cli::NotSaved, computer.why);

        const Json own = computer.own();

        REQUIRE((own["self_update"]["enabled"] == Json(false) && own["policy_repo"].isString() &&
                 own["root_certificate"].isString()));

        // a fleet takes the place of all that, and leaves what was chosen here
        UpdateFolder other;
        const std::string code =
            EnrollCode::from(Crypto::randomBytes(EnrollCode::kHalf), Crypto::generateKeyPair().secretKey)->text();
        Json file = other.settings();

        file.set("enroll_code", code).set("report", Json().set("url", "http://192.0.2.1:8446"));
        REQUIRE_MESSAGE(computer.hand("join", file.dump()) != Cli::NotSaved, computer.why);

        const Json now = computer.own();

        REQUIRE((now["policy_repo"].isNull() && now["policy_ref"].isNull() && now["source"] == file["source"] &&
                 now["root_certificate"] == file["root_certificate"] && now["self_update"]["enabled"] == Json(false)));
    }
};

UPDRAFT_CASE(TstLegacySettings, theWindowSeesWhatTheClientShows)
UPDRAFT_CASE(TstLegacySettings, changesAreSavedTogether)
UPDRAFT_CASE(TstLegacySettings, whatCanBeChosenIsTaken)
UPDRAFT_CASE(TstLegacySettings, listsWithPartsOpenInPlace)
UPDRAFT_CASE(TstLegacySettings, aPasswordIsNeverShown)
UPDRAFT_CASE(TstLegacySettings, theFleetsValueIsKeptAndGivenBack)
UPDRAFT_CASE(TstLegacySettings, onlyWhatTheWindowMadeIsTaken)
UPDRAFT_CASE(TstLegacySettings, aComputerJoinsAnotherFleet)
UPDRAFT_CASE(TstLegacySettings, aComputerWithoutSettingsGetsAFile)
