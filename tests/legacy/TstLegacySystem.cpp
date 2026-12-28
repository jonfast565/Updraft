// The operating system's settings on an old computer: files, registry values and NT's services, as the fleet says.
#include "FakeAccess.h"
#include "FakeValues.h"
#include "LegacySystemMachine.h"
#include "UpdateFolder.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/CentralSettings.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/FileSettings.h"
#include "updraft/legacy/NtRights.h"
#include "updraft/legacy/OwnFile.h"
#include "updraft/legacy/RegistrySettings.h"
#include "updraft/legacy/ServiceSettings.h"
#include "updraft/legacy/SettingsBook.h"
#include "updraft/legacy/State.h"
#include "updraft/legacy/StateFile.h"
#include "updraft/model/SystemReport.h"

using namespace updraft;
using base::Crypto;
using base::Fs;
using base::Json;
using base::Text;
using legacy::Cli;
using legacy::NtRights;
using legacy::OwnFile;
using legacy::RegValue;
using legacy::SettingsBook;
using test::FakeAccess;
using test::FakeValues;
using test::UpdateFolder;
using Is = SystemState::Is;
using Readers = SystemItem::Readers;

namespace
{

Json json(const std::string& text)
{
    std::string why;
    const auto parsed = Json::parse(text, &why);

    REQUIRE_MESSAGE(parsed, text);
    return *parsed;
}

}

class TstLegacySystem
{
    struct Computer
    {
        Computer()
        {
            u.policy(1);
            u.release("1.0.0");
            Fs::makeDirs(root());
        }

        ~Computer()
        {
            std::error_code ec;

            std::filesystem::remove_all(place, ec);
        }

        Computer(const Computer&) = delete;
        Computer& operator=(const Computer&) = delete;
        UpdateFolder u;
        LegacySystemMachine m;
        std::string why;
        // Not a TempDir: that has Updraft's name, and what has it stays as it is.
        const std::string place =
            "/" + std::filesystem::canonical(std::filesystem::temp_directory_path()).relative_path().generic_string() +
            "/tst-system-" + Crypto::toHex(Crypto::randomBytes(8));

        std::string root() const { return place; }

        std::string path(const char* name) const { return root() + "/" + name; }

        static std::string read(const std::string& p) { return Fs::readFile(p, 1 << 22).value_or("-"); }

        int run(const Json& system)
        {
            u.put(u.state() + "/config.jsn", u.settings().set("system", system).dump());

            Cli cli(m, u.state());
            const int code = cli.run({ "check" });

            why = cli.error();
            m.time += std::chrono::hours(1);
            return code;
        }

        legacy::State state()
        {
            legacy::StateFile file(m, u.state());
            const auto loaded = file.load(&why);

            REQUIRE_MESSAGE(loaded, why);
            return *loaded;
        }

        std::string how(const std::string& id)
        {
            const auto report = SystemReport::read(Json::parse(state().system).value_or(Json()));
            const auto it = report ? report->states.find(id) : SystemReport::States::const_iterator();

            return !report || it == report->states.end() ? "-"
                                                         : std::string(SystemState::word(it->second.is)) +
                                                               (it->second.why.empty() ? "" : " " + it->second.why);
        }

        Json file(const char* name, const std::string& text) const
        {
            return json(R"({"apply":"keep","files":{"motd":{"system":"macos"}}})")
                .set("files",
                     Json().set("motd", Json().set("system", "macos").set("path", path(name)).set("text", text)));
        }
    };

    static SystemItem item(const std::string& id, const char* wanted, const std::string& system)
    {
        const auto currentItem = SystemItem::of(id, json(wanted), system);

        REQUIRE(currentItem);
        return *currentItem;
    }

public:
    void aFileIsKeptAndGivenBack()
    {
        Computer computer;
        const std::string motd = computer.path("motd");

        computer.u.put(motd, "old");
        computer.m.access.owners[motd] = "kim";
        REQUIRE_MESSAGE(computer.run(computer.file("motd", "new")) == Cli::Ok, computer.why);
        UPDRAFT_COMPARE(computer.read(motd), std::string("new"));
        UPDRAFT_COMPARE(computer.m.access.owners[motd], std::string("kim"));
        UPDRAFT_COMPARE(computer.how("file:motd"), std::string("in-place"));

        const std::string told = computer.state().system;

        computer.run(computer.file("motd", "new"));
        UPDRAFT_COMPARE(computer.state().system, told); // nothing new: the same report
        computer.u.put(motd, "somebody else's");
        computer.run(computer.file("motd", "new"));
        UPDRAFT_COMPARE(computer.read(motd), std::string("new"));
        computer.run(json(R"({"apply":"keep"})"));
        UPDRAFT_COMPARE(computer.read(motd), std::string("old"));
        REQUIRE((computer.state().kept.empty() && computer.m.list(computer.u.state() + "/kept").empty()));
        computer.run(computer.file("deep/in/motd", "new"));
        UPDRAFT_COMPARE(computer.read(computer.path("deep/in/motd")), std::string("new"));
        computer.run(json(R"({"apply":"off"})")); // it just isn't kept any more
        REQUIRE((computer.read(computer.path("deep/in/motd")) == "new" && computer.state().system.empty()));
    }

    void whatStaysAsItIs()
    {
        Computer computer;

        computer.u.put(computer.path("real"), "x");
        std::filesystem::create_symlink(computer.path("real"), computer.path("link"));
        Fs::makeDirs(computer.path("folder"));

        const auto how = [&](Json f)
        {
            computer.run(f);
            return computer.how("file:motd");
        };

        UPDRAFT_COMPARE(how(computer.file("link", "new")), std::string("impossible a-link"));
        UPDRAFT_COMPARE(how(computer.file("folder", "new")), std::string("impossible no-file"));
        UPDRAFT_COMPARE(how(computer.file("updraft.conf", "new")), std::string("impossible own-file"));
        UPDRAFT_COMPARE(how(computer.file("real", "new").set("apply", "watch")), std::string("differs"));

        Json file = computer.file("real", "new");

        file.set("files", Json().set("motd", Json(file["files"]["motd"]).set("restart", "web")));
        UPDRAFT_COMPARE(how(file), std::string("impossible no-restart"));
        computer.m.access.shared = computer.path(""); // whoever may change the folder could lead the file elsewhere
        UPDRAFT_COMPARE(how(computer.file("real", "new")), std::string("impossible others-folder"));
        computer.m.access.shared.clear();
        computer.m.access.knowsRights = false;
        file = computer.file("real", "new");
        file.set("files", Json().set("motd", Json(file["files"]["motd"]).set("readers", "admins")));
        UPDRAFT_COMPARE(how(file), std::string("impossible no-rights"));
        computer.m.floor.admin = false;
        UPDRAFT_COMPARE(how(computer.file("real", "new")), std::string("impossible own-user"));
        UPDRAFT_COMPARE(computer.read(computer.path("real")), std::string("x"));
        computer.m.keeps = nullptr; // Mac OS 9: the file says what can't be, so it is refused
        REQUIRE((computer.run(computer.file("real", "new")) == Cli::Failed &&
                 Text::contains(computer.why, "nothing like it")));
    }

    void whatEachSystemCan()
    {
        LegacySystemMachine machine;

        const auto can = [&machine]
        {
            std::string all;

            for (const char* p :
            {
                "apply", "firewall", "screen_lock", "updates", "give_back", "services", "files", "registry",
                "preferences"
            })
            {
                if (legacy::CentralSettings::follows(std::string("system.") + p, machine))
                {
                    all += std::string(p) + " ";
                }
            }

            return all;
        };

        UPDRAFT_COMPARE(can(), std::string("apply files "));
        machine.access.nt = true;
        UPDRAFT_COMPARE(can(), std::string("apply services files registry "));
        machine.keeps = nullptr;
        UPDRAFT_COMPARE(can(), std::string());
    }

    void valuesOfTheRegistry()
    {
        FakeValues values;
        legacy::RegistrySettings part(values, legacy::Charset::Name::Windows1252);
        const auto text =
            item("registry:a", R"({"path":"SOFTWARE\\Acme","key":"Name","type":"sz","text":"Käthe"})", "windows");

        UPDRAFT_COMPARE(int(part.look(text).state.is), int(Is::Differs));
        REQUIRE((part.look(text).now.isNull() && part.apply(text, {}).ok));
        UPDRAFT_COMPARE(values.all["HKLM\\SOFTWARE\\Acme|Name"].bytes, std::string("K\xE4the\0", 6));
        values.all["HKLM\\SOFTWARE\\Acme|Name"].bytes.pop_back(); // written without its end
        UPDRAFT_COMPARE(int(part.look(text).state.is), int(Is::InPlace));
        REQUIRE((part.restore(text, Json()).ok && values.all.empty() && part.restore(text, Json()).ok));

        const auto number =
            item("registry:b", R"({"path":"SOFTWARE\\Acme","key":"N","type":"dword","text":"258"})", "windows");

        values.write("HKLM\\SOFTWARE\\Acme", "N", RegValue::text("258"));

        const Json before = part.look(number).now;

        REQUIRE((part.look(number).state.is == Is::Differs && part.apply(number, before).ok));
        UPDRAFT_COMPARE(values.all["HKLM\\SOFTWARE\\Acme|N"].bytes, std::string("\2\1\0\0", 4));
        REQUIRE((part.restore(number, before).ok && values.all["HKLM\\SOFTWARE\\Acme|N"] == RegValue::text("258")));

        const auto many =
            item("registry:c", R"({"path":"SOFTWARE\\Acme","key":"L","type":"multi","text":"a\nbc"})", "windows");

        REQUIRE(part.apply(many, {}).ok);
        UPDRAFT_COMPARE(values.all["HKLM\\SOFTWARE\\Acme|L"].bytes, std::string("a\0bc\0\0", 6));
        UPDRAFT_COMPARE(int(part.look(many).state.is), int(Is::InPlace));
    }

    void servicesOfNt()
    {
        FakeAccess access;
        legacy::ServiceSettings part(access);
        const auto on = item("service:s", R"({"service":"Spooler","running":true})", "windows");
        const auto off = item("service:s", R"({"service":"Spooler","running":false})", "windows");

        UPDRAFT_COMPARE(part.look(on).state.why, std::string("no-service"));
        UPDRAFT_COMPARE(int(part.look(off).state.is), int(Is::InPlace));
        access.all["Spooler"] = { true, false, false, 4, "", "" };

        const Json disabled = part.look(on).now;

        REQUIRE((part.apply(on, disabled).ok && part.look(on).state.is == Is::InPlace));
        UPDRAFT_COMPARE(Text::join(access.did, ", "), std::string("Spooler starts 2, Spooler up"));
        access.did.clear();
        REQUIRE((part.restore(on, disabled).ok && access.all["Spooler"].start == 4 && !access.all["Spooler"].up));
        access.all["Spooler"] = { true, true, false, 4, "", "" }; // it runs, though nobody could start it now

        const Json odd = part.look(off).now;

        REQUIRE((part.apply(off, odd).ok && access.all["Spooler"].start == 4 && !access.all["Spooler"].up));
        REQUIRE((part.restore(off, odd).ok && access.all["Spooler"].start == 4 && access.all["Spooler"].up));
        access.all["Spooler"].fixed = "own-service";
        UPDRAFT_COMPARE(part.look(off).state.why, std::string("own-service"));
        access.all["Spooler"] = { true, false, true, 2, "", "" };
        UPDRAFT_COMPARE(int(part.look(on).state.is), int(Is::Unknown));
    }

    // The service does not come up with the new file, so it gets the one it came up with.
    void aFileThatBreaksItsService()
    {
        Computer computer;
        computer.m.access.name = "windows";
        computer.m.access.nt = true;
        computer.m.access.all["web"] = { true, true, false, 2, "", "" };
        computer.m.access.broken = "web";

        computer.u.put(computer.path("web.ini"), "good");

        legacy::FileSettings part(computer.m, computer.m.access, computer.u.state());
        SystemItem systemItem = item("file:web", R"({"path":"x","text":"bad","readers":0,"restart":"web"})", "windows");
        systemItem.path = computer.path("web.ini");
        const Json now = part.look(systemItem).now;

        REQUIRE(part.keep(systemItem, now).ok);

        const auto done = part.apply(systemItem, now);

        REQUIRE((!done.ok && done.why == "restart: timeout"));
        UPDRAFT_COMPARE(computer.read(computer.path("web.ini")), std::string("good"));
    }

    void whoMayReadAFileOnNt()
    {
        for (const bool shut : { false, true })
        {
            const std::string all = NtRights::make(Readers::Everyone, shut);
            const std::string admins = NtRights::make(Readers::Admins, shut);

            REQUIRE((NtRights::fits(Readers::Everyone, all) && !NtRights::fits(Readers::Admins, all) &&
                     !NtRights::hasOwner(all)));
            REQUIRE((NtRights::fits(Readers::Admins, admins) && !NtRights::fits(Readers::Everyone, admins)));

            for (std::size_t n = 0; n < all.size(); ++n)
            {
                REQUIRE((!NtRights::fits(Readers::Everyone, all.substr(0, n)) &&
                         !NtRights::fits(Readers::Admins, admins.substr(0, std::min(n, admins.size() - 1)))));
            }

            for (std::size_t at = 0; at < all.size(); ++at)
            {
                for (const int flip : { 1, 0x80, 0xff })
                {
                    std::string bad = all;
                    bad[at] = char(bad[at] ^ flip);

                    NtRights::fits(Readers::Everyone, bad);
                } // only: it ends
            }
        }

        UPDRAFT_COMPARE(Crypto::toHex(NtRights::make(Readers::Admins, true)),
                        std::string("0100049000000000000000000000000014000000"
                                    "0200340002000000"
                                    "00001400ff011f00010100000000000512000000"
                                    "00001800ff011f0001020000000000052000000020020000"));
    }

    void theOwnWindowSaysHowItStands()
    {
        Computer computer;
        computer.m.access.name = "windows";
        computer.m.access.nt = true;
        computer.m.access.all["Spooler"] = { true, true, false, 2, "", "" };

        REQUIRE_MESSAGE(
            computer.run(json(
                R"({"apply":"keep","services":{"print":{"system":"windows","service":"Spooler","state":"running"},"web":{"system":"windows","service":"W3SVC","state":"running"}}})")) ==
                Cli::Ok,
            computer.why);

        SettingsBook book{ legacy::Charset::Name::Windows1252 };

        book.read(computer.read(computer.u.state() + "/" + OwnFile::kShown));

        const auto all = book.lines();

        const auto hasName = [](const auto& l)
        {
            return l.name == "Operating system: Services";
        };

        const auto it = std::ranges::find_if(all, hasName);

        REQUIRE(it != all.end());
        UPDRAFT_COMPARE(it->from, std::string("1 of 2 not in place"));
        book.choose(int(it - all.begin()));
        REQUIRE_MESSAGE(Text::contains(book.about(), "web: Not possible: there is no such service."), book.about());
    }

    // New settings that keep the computer from its server are undone, and so is what they did.
    void settingsThatFailAreUndone()
    {
        Computer computer;

        computer.u.put(computer.path("motd"), "old");
        REQUIRE(computer.run(Json(Json::Object{})) == Cli::Ok);

        SettingsKeeper keeper;

        keeper.offer(
            { SettingsSchema::Part::Protected, 1, "m", {}, Json().set("system", computer.file("motd", "new")) });

        auto state = computer.state();
        state.settings = keeper.dump();
        legacy::StateFile file(computer.m, computer.u.state());

        REQUIRE((file.save(state, &computer.why) && keeper.onTrial()));
        computer.run(Json(Json::Object{}));
        UPDRAFT_COMPARE(computer.read(computer.path("motd")), std::string("new"));

        for (int i = 0; i < SettingsKeeper::kStarts; ++i)
        {
            computer.run(Json(Json::Object{}));
        }

        UPDRAFT_COMPARE(computer.read(computer.path("motd")), std::string("old"));
        REQUIRE(computer.state().kept.empty());
    }
};

UPDRAFT_CASE(TstLegacySystem, aFileIsKeptAndGivenBack)
UPDRAFT_CASE(TstLegacySystem, whatStaysAsItIs)
UPDRAFT_CASE(TstLegacySystem, whatEachSystemCan)
UPDRAFT_CASE(TstLegacySystem, valuesOfTheRegistry)
UPDRAFT_CASE(TstLegacySystem, servicesOfNt)
UPDRAFT_CASE(TstLegacySystem, aFileThatBreaksItsService)
UPDRAFT_CASE(TstLegacySystem, whoMayReadAFileOnNt)
UPDRAFT_CASE(TstLegacySystem, theOwnWindowSaysHowItStands)
UPDRAFT_CASE(TstLegacySystem, settingsThatFailAreUndone)
