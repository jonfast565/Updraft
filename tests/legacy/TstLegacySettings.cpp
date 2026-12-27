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
#include "updraft/model/EnrolCode.h"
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
            Cli c(m, u.state());
            const int code = c.run(args);
            why = c.error();
            ini = c.view().ini();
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
            auto s = file.load(&why);
            REQUIRE(s);
            SettingsKeeper k;
            k.offer({ SettingsSchema::Part::Everyday, 1, "m", {}, made });
            s->settings = k.dump();
            REQUIRE(file.save(*s, &why));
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
        Computer c;
        c.settings.set("proxy", "http://kim:hidden-word@proxy.example.org:8080");
        c.put();
        REQUIRE(c.run({ "check" }) == Cli::Ok);
        const std::string shown = c.read(OwnFile::kShown);
        REQUIRE((!Text::contains(shown, "hidden-word") && !Text::contains(c.ini, "hidden-word")));
        REQUIRE((c.book.lines().size() > 25 && c.book.views().size() > 8));

        for (int i = 0; i < int(c.book.lines().size()); ++i)
        {
            // each opens, and is left as it was
            c.book.choose(i);
            const auto l = c.line();
            REQUIRE_MESSAGE((!l.value.empty() && !l.from.empty() && !Text::contains(l.name, ": :")), l.name);
            REQUIRE((c.book.buttons().size() <= SettingsBook::kMostButtons &&
                     c.book.foot().size() <= SettingsBook::kMostButtons));

            if (!c.offers(Do::Open))
            {
                continue;
            }

            REQUIRE(c.book.field().control == Control::Nothing);
            c.book.press(Do::Open);
            REQUIRE(!c.book.first());
            c.book.press(Do::Cancel);
            REQUIRE((c.book.first() && c.book.chosen() == i && c.book.waiting() == 0));
        }

        REQUIRE(c.choose("Fleet: Root certificate"));
        REQUIRE((c.book.buttons().empty() && Text::contains(c.book.about(), "Fingerprint: ")));
        c.settings.set("self_service", *Json::parse(R"({"services":["Spooler"]})")); // not on this system
        c.put();
        REQUIRE(c.run({ "check" }) == Cli::Failed);
        c.book.setView(3);
        REQUIRE((c.book.lines().empty() && c.book.wrong() && Text::contains(c.book.about(), "self_service.services")));
    }

    void changesAreSavedTogether()
    {
        Computer c;
        c.put();
        c.run({ "check" });
        REQUIRE((c.choose("Updates: Install") && c.book.field().control == Control::Choice &&
                 c.book.field().choices == std::vector<std::string>{ "By itself", "Ask first" }));
        c.book.pick(0);
        REQUIRE((c.line().from == "Not saved" && c.line().value == "By itself"));
        REQUIRE((c.choose("Scripts: Allowed") && c.book.field().control == Control::Check));
        c.book.check(true);
        REQUIRE(c.choose("Scripts: Interpreters"));
        c.book.press(Do::Open);
        REQUIRE(!c.book.lines().empty());
        c.book.check(true);
        c.book.press(Do::Done);
        REQUIRE((c.book.first() && c.book.waiting() == 3));
        REQUIRE(c.choose("Where updates come from: Address"));
        const std::string source = c.book.field().text;
        c.book.type("nonsense");
        REQUIRE((c.book.wrong() && !c.offers(Do::Save) && c.book.waiting() == 3));
        c.book.type("gopher://10.0.0.2/1/updates");
        REQUIRE((!c.book.wrong() && c.book.waiting() == 4));
        c.book.type(source);
        REQUIRE((c.book.waiting() == 3 && c.offers(Do::Save)));
        REQUIRE(c.own()["scripts"].isNull());
        REQUIRE_MESSAGE(c.save() == Cli::Ok, c.why);
        REQUIRE((c.own()["install_mode"] == Json("auto") && c.own()["scripts"]["enabled"] == Json(true) &&
                 c.own()["scripts"]["interpreters"].size() == 1));
        REQUIRE((c.book.waiting() == 0 && c.book.about() == "Saved."));
        REQUIRE((c.choose("Scripts: Allowed") && c.line().from == "This computer" && c.line().value == "On"));
        REQUIRE(c.m.runs.size() == 1); // and it works with them at once
    }

    // What the window offers or lets one type is what the client takes.
    void whatCanBeChosenIsTaken()
    {
        Computer c;
        c.settings.set("report", Json().set("url", "http://192.0.2.1:8446"));
        c.put();
        c.run({ "status" });
        const Json rows = Json::parse(c.read(OwnFile::kShown)).value_or(Json())["settings"]["rows"];
        std::string refused;
        const auto tries = [&](const std::string& path, const Json& v)
        {
            Json with = c.settings;
            SettingsSchema::set(&with, path, v);

            if (std::string why; !legacy::CentralSettings::alone(with, c.m, &why))
            {
                refused += path + " " + v.dump() + ": " + why + "\n";
            }
        };

        for (const Json& r : rows.array())
        {
            const std::string path = r["path"].asString();
            const auto& e = *settings::LocalSettings::any(path);

            const settings::SettingEditor editor(e, {}, settings::SettingsFor::OldClients);
            if (e.type == SettingsSchema::Type::Choice)
            {
                for (const std::string& o : editor.options())
                {
                    tries(path, o);
                }
            }

            if (e.type == SettingsSchema::Type::Flag)
            {
                for (const bool on : { true, false })
                {
                    tries(path, on);
                }
            }

            if (path == "scripts.interpreters")
            {
                for (const std::string& one : settings::SettingCheck::known(e))
                {
                    tries(path, Json(Json::Array{}).push(one));
                }
            }

            if (e.type != SettingsSchema::Type::Number)
            {
                continue;
            }

            for (const std::int64_t n : { e.least, e.most })
            {
                tries(path, n);
            }
        }

        UPDRAFT_COMPARE(refused, std::string());
    }

    void listsWithPartsOpenInPlace()
    {
        Computer c;
        c.put();
        c.run({ "check" });
        REQUIRE((c.choose("Updates: Products") || c.choose("Products: Products") ||
                 c.choose("Where updates come from: Products")));
        c.book.press(Do::Open);
        REQUIRE((c.book.lines().size() == 1 && c.book.lines()[0].name == "fix"));
        c.book.press(Do::Add);
        REQUIRE((c.line().name == "Name" && c.book.field().control == Control::Text));
        c.book.press(Do::Done);
        REQUIRE((c.book.lines().size() == 2 && !c.offers(Do::Done) && c.offers(Do::Cancel))); // it has no name yet
        c.book.press(Do::Open);
        c.book.type("word");
        REQUIRE(c.choose("Check afterwards"));
        c.book.press(Do::Open);

        for (const char* one : { "/bin/check", "-x", "-x" })
        {
            c.book.type(one);
            c.book.press(Do::Add);
        }

        c.book.press(Do::Done);
        REQUIRE((c.line().name == "Check afterwards" && c.line().value == "/bin/check, -x, -x"));
        c.book.press(Do::Done);
        c.book.press(Do::Done);
        REQUIRE_MESSAGE(c.book.waiting() == 1, c.book.about());
        REQUIRE_MESSAGE(c.save() == Cli::Ok, c.why);
        REQUIRE((c.own()["products"][1]["name"] == Json("word") && c.own()["products"][1]["health_check"].size() == 3));
    }

    // A password that was typed and deleted again is the one from before, not its first letter.
    void aPasswordIsNeverShown()
    {
        Computer c;
        c.settings.set("proxy", "http://kim:hidden-word@proxy.example.org:8080");
        c.put();
        c.run({ "check" });
        REQUIRE(c.choose("Network: Proxy"));
        c.book.press(Do::Open);
        REQUIRE(
            (c.choose("Password") && c.line().value == "Set" && c.book.field().secret && c.book.field().text.empty()));

        for (const char* typed : { "n", "ne", "n", "" })
        {
            c.book.type(typed);
        }

        REQUIRE(c.choose("Port"));
        c.book.type("3128");
        c.book.press(Do::Done);
        REQUIRE(!Text::contains(c.book.changes(), "hidden-word"));
        REQUIRE_MESSAGE(c.save() == Cli::Ok, c.why);
        REQUIRE(c.own()["proxy"] == Json("http://kim:hidden-word@proxy.example.org:3128"));
    }

    void theFleetsValueIsKeptAndGivenBack()
    {
        Computer c;
        c.m.onConnect = [](const std::string&, int, std::string* w)
        {
            *w = "no network";
            return nullptr;
        };

        c.settings.set("report", Json().set("url", "http://192.0.2.1:8446"));
        c.put();
        c.run({ "check" });
        c.fleet(*Json::parse(R"({"undo_window_hours":5,"terminal":{"enabled":true}})")); // no terminal here
        c.run({ "check" });
        c.book.setView(2);
        REQUIRE((c.book.lines().size() == 1 && c.line().value == "5" && !c.book.field().can &&
                 Text::contains(c.book.about(), "Set by the fleet.")));
        c.book.press(Do::Keep);
        REQUIRE((c.book.lines().empty() && c.book.about() == "The fleet has set nothing here."));
        c.book.setView(3);
        REQUIRE((c.book.lines().size() == 1 && c.line().value == "5"));
        c.book.type("9");
        REQUIRE_MESSAGE(c.save() == Cli::Ok, c.why);
        REQUIRE((c.own()["undo_window_hours"] == Json(9) && c.own()["locks"][0] == Json("undo_window_hours")));
        REQUIRE((c.book.lines().size() == 1 && c.line().from == "Kept here"));
        c.book.press(Do::GiveBack);
        REQUIRE_MESSAGE(c.save() == Cli::Ok, c.why);
        REQUIRE(c.own()["locks"].size() == 0);
        c.book.setView(2);
        REQUIRE((c.book.lines().size() == 1 && c.line().value == "5"));
    }

    void onlyWhatTheWindowMadeIsTaken()
    {
        Computer c;
        c.put();
        c.run({ "check" });
        const std::string before = c.read("config.jsn");
        REQUIRE(c.choose("Scripts: Allowed"));
        c.book.check(true);
        const std::string changes = c.book.changes();
        c.u.put(c.file("x"), changes + " ");
        REQUIRE((c.run({ "settings", c.file("x"), Crypto::sha256Hex(changes) }) == Cli::NotSaved &&
                 Text::contains(c.why, "not the ones")));
        REQUIRE(c.run({ "settings", c.file("none"), Crypto::sha256Hex(changes) }) == Cli::NotSaved);
        REQUIRE(c.read("config.jsn") == before);
        REQUIRE_MESSAGE(c.hand("settings", changes) == Cli::Ok, c.why);
        REQUIRE((c.hand("settings", changes) == Cli::NotSaved &&
                 Text::contains(c.book.about(), "meanwhile"))); // made on older ones
        c.book.onlyLooks("Only an administrator can change settings.");
        REQUIRE((c.choose("Scripts: Allowed") && !c.book.field().can && !c.offers(Do::Save) && !c.offers(Do::Join)));
        c.book.check(false);
        REQUIRE(c.book.waiting() == 0);
    }

    void aComputerJoinsAnotherFleet()
    {
        Computer c;
        c.settings.set("undo_window_hours", 7);
        c.put();
        c.run({ "check" });
        c.fleet(*Json::parse(R"({"install_mode":"auto"})"));
        const auto version = [&c]
        {
            std::string why;
            return legacy::StateFile(c.m, c.u.state()).load(&why);
        };

        REQUIRE(!version()->trust.empty());
        UpdateFolder other;
        const std::string code =
            EnrolCode::from(Crypto::randomBytes(EnrolCode::kHalf), Crypto::generateKeyPair().secretKey)->text();
        Json file = other.settings();
        file.set("enrol_code", code)
            .set("undo_window_hours", 1)
            .set("report", Json().set("url", "http://192.0.2.1:8446").set("commands", true));
        REQUIRE(!c.book.joining("nonsense").problem.empty());
        REQUIRE(Text::contains(
            c.book.joining(Json(file).set("report", Json().set("url", "https://f.example.org")).dump()).problem,
            "Old system"));
        const auto j = c.book.joining(file.dump());
        REQUIRE((j.problem.empty() &&
                 Text::contains(j.question, Crypto::sha256Hex(other.fleet.root.front().der()).substr(0, 4) + " ")));
        c.m.onConnect = [](const std::string&, int, std::string* w)
        {
            *w = "no network";
            return nullptr;
        };

        REQUIRE(c.hand("join", file.dump()) != Cli::NotSaved);
        REQUIRE(c.book.about() == "Saved."); // though nobody answers there
        const Json now = c.own();
        REQUIRE((now["root_certificate"] == file["root_certificate"] && now["enrol_code"] == Json(code) &&
                 now["source"] == file["source"]));
        REQUIRE((now["undo_window_hours"] == Json(7) &&
                 now["report"]["url"] == Json("http://192.0.2.1:8446"))); // its own stays
        REQUIRE((version()->settings.empty() && !version()->member.joined()));
        REQUIRE((!Text::contains(c.read(OwnFile::kShown), code) && !Text::contains(c.ini, code)));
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
