// The operating system's settings on an old computer: files, registry values and NT's services, as the fleet says.
#include "updraft/base/Text.h"
#include "updraft/legacy/CentralSettings.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/NtRights.h"
#include "updraft/legacy/OwnFile.h"
#include "updraft/legacy/SettingsBook.h"
#include "updraft/legacy/State.h"
#include "updraft/legacy/SystemSettings.h"
#include "updraft/model/SystemReport.h"

#include "LegacyFixture.h"
#include "PretendSystem.h"

#include <map>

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
using test::Ground;
using test::UpdateFolder;
using Is = SystemState::Is;
using Kind = SystemItem::Kind;
using Readers = SystemItem::Readers;

namespace
{

class Machine : public test::FakeMachine
{
public:
    Machine()
    {
        ground = &floor;
        keeps = &access;
    }

    Ground floor;
    FakeAccess access;
};

Json json(const std::string& text)
{
    std::string why;
    const auto o = Json::parse(text, &why);
    REQUIRE_MESSAGE(o, text);
    return *o;
}

} // namespace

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
        Machine m;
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
            Cli c(m, u.state());
            const int code = c.run({ "check" });
            why = c.error();
            m.time += std::chrono::hours(1);
            return code;
        }

        legacy::State state()
        {
            legacy::StateFile file(m, u.state());
            const auto s = file.load(&why);
            REQUIRE_MESSAGE(s, why);
            return *s;
        }

        std::string how(const std::string& id)
        {
            const auto r = SystemReport::read(Json::parse(state().system).value_or(Json()));
            const auto it = r ? r->states.find(id) : SystemReport::States::const_iterator();
            return !r || it == r->states.end() ? "-"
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
        const auto i = SystemItem::of(id, json(wanted), system);
        REQUIRE(i);
        return *i;
    }

public:
    void aFileIsKeptAndGivenBack()
    {
        Computer c;
        const std::string motd = c.path("motd");
        c.u.put(motd, "old");
        c.m.access.owners[motd] = "kim";
        REQUIRE_MESSAGE(c.run(c.file("motd", "new")) == Cli::Ok, c.why);
        UPDRAFT_COMPARE(c.read(motd), std::string("new"));
        UPDRAFT_COMPARE(c.m.access.owners[motd], std::string("kim"));
        UPDRAFT_COMPARE(c.how("file:motd"), std::string("in-place"));
        const std::string told = c.state().system;
        c.run(c.file("motd", "new"));
        UPDRAFT_COMPARE(c.state().system, told); // nothing new: the same report
        c.u.put(motd, "somebody else's");
        c.run(c.file("motd", "new"));
        UPDRAFT_COMPARE(c.read(motd), std::string("new"));
        c.run(json(R"({"apply":"keep"})"));
        UPDRAFT_COMPARE(c.read(motd), std::string("old"));
        REQUIRE((c.state().kept.empty() && c.m.list(c.u.state() + "/kept").empty()));
        c.run(c.file("deep/in/motd", "new"));
        UPDRAFT_COMPARE(c.read(c.path("deep/in/motd")), std::string("new"));
        c.run(json(R"({"apply":"off"})")); // it just isn't kept any more
        REQUIRE((c.read(c.path("deep/in/motd")) == "new" && c.state().system.empty()));
    }

    void whatStaysAsItIs()
    {
        Computer c;
        c.u.put(c.path("real"), "x");
        std::filesystem::create_symlink(c.path("real"), c.path("link"));
        Fs::makeDirs(c.path("folder"));
        const auto how = [&](Json f)
        {
            c.run(f);
            return c.how("file:motd");
        };

        UPDRAFT_COMPARE(how(c.file("link", "new")), std::string("impossible a-link"));
        UPDRAFT_COMPARE(how(c.file("folder", "new")), std::string("impossible no-file"));
        UPDRAFT_COMPARE(how(c.file("updraft.conf", "new")), std::string("impossible own-file"));
        UPDRAFT_COMPARE(how(c.file("real", "new").set("apply", "watch")), std::string("differs"));
        Json f = c.file("real", "new");
        f.set("files", Json().set("motd", Json(f["files"]["motd"]).set("restart", "web")));
        UPDRAFT_COMPARE(how(f), std::string("impossible no-restart"));
        c.m.access.shared = c.path(""); // whoever may change the folder could lead the file elsewhere
        UPDRAFT_COMPARE(how(c.file("real", "new")), std::string("impossible others-folder"));
        c.m.access.shared.clear();
        c.m.access.knowsRights = false;
        f = c.file("real", "new");
        f.set("files", Json().set("motd", Json(f["files"]["motd"]).set("readers", "admins")));
        UPDRAFT_COMPARE(how(f), std::string("impossible no-rights"));
        c.m.floor.admin = false;
        UPDRAFT_COMPARE(how(c.file("real", "new")), std::string("impossible own-user"));
        UPDRAFT_COMPARE(c.read(c.path("real")), std::string("x"));
        c.m.keeps = nullptr; // Mac OS 9: the file says what can't be, so it is refused
        REQUIRE((c.run(c.file("real", "new")) == Cli::Failed && Text::contains(c.why, "nothing like it")));
    }

    void whatEachSystemCan()
    {
        Machine m;
        const auto can = [&m]
        {
            std::string all;

            for (const char* p :
            {
                "apply", "firewall", "screen_lock", "updates", "give_back", "services", "files", "registry",
                "preferences"
            })
            {
                if (legacy::CentralSettings::follows(std::string("system.") + p, m))
                {
                    all += std::string(p) + " ";
                }
            }

            return all;
        };

        UPDRAFT_COMPARE(can(), std::string("apply files "));
        m.access.nt = true;
        UPDRAFT_COMPARE(can(), std::string("apply services files registry "));
        m.keeps = nullptr;
        UPDRAFT_COMPARE(can(), std::string());
    }

    void valuesOfTheRegistry()
    {
        FakeValues v;
        legacy::RegistrySettings part(v, legacy::Charset::Name::Windows1252);
        const auto text =
            item("registry:a", R"({"path":"SOFTWARE\\Acme","key":"Name","type":"sz","text":"Käthe"})", "windows");
        UPDRAFT_COMPARE(int(part.look(text).state.is), int(Is::Differs));
        REQUIRE((part.look(text).now.isNull() && part.apply(text, {}).ok));
        UPDRAFT_COMPARE(v.all["HKLM\\SOFTWARE\\Acme|Name"].bytes, std::string("K\xE4the\0", 6));
        v.all["HKLM\\SOFTWARE\\Acme|Name"].bytes.pop_back(); // written without its end
        UPDRAFT_COMPARE(int(part.look(text).state.is), int(Is::InPlace));
        REQUIRE((part.restore(text, Json()).ok && v.all.empty() && part.restore(text, Json()).ok));
        const auto number =
            item("registry:b", R"({"path":"SOFTWARE\\Acme","key":"N","type":"dword","text":"258"})", "windows");
        v.write("HKLM\\SOFTWARE\\Acme", "N", RegValue::text("258"));
        const Json before = part.look(number).now;
        REQUIRE((part.look(number).state.is == Is::Differs && part.apply(number, before).ok));
        UPDRAFT_COMPARE(v.all["HKLM\\SOFTWARE\\Acme|N"].bytes, std::string("\2\1\0\0", 4));
        REQUIRE((part.restore(number, before).ok && v.all["HKLM\\SOFTWARE\\Acme|N"] == RegValue::text("258")));
        const auto many =
            item("registry:c", R"({"path":"SOFTWARE\\Acme","key":"L","type":"multi","text":"a\nbc"})", "windows");
        REQUIRE(part.apply(many, {}).ok);
        UPDRAFT_COMPARE(v.all["HKLM\\SOFTWARE\\Acme|L"].bytes, std::string("a\0bc\0\0", 6));
        UPDRAFT_COMPARE(int(part.look(many).state.is), int(Is::InPlace));
    }

    void servicesOfNt()
    {
        FakeAccess a;
        legacy::ServiceSettings part(a);
        const auto on = item("service:s", R"({"service":"Spooler","running":true})", "windows"),
                   off = item("service:s", R"({"service":"Spooler","running":false})", "windows");
        UPDRAFT_COMPARE(part.look(on).state.why, std::string("no-service"));
        UPDRAFT_COMPARE(int(part.look(off).state.is), int(Is::InPlace));
        a.all["Spooler"] = { true, false, false, 4, "", "" };
        const Json disabled = part.look(on).now;
        REQUIRE((part.apply(on, disabled).ok && part.look(on).state.is == Is::InPlace));
        UPDRAFT_COMPARE(Text::join(a.did, ", "), std::string("Spooler starts 2, Spooler up"));
        a.did.clear();
        REQUIRE((part.restore(on, disabled).ok && a.all["Spooler"].start == 4 && !a.all["Spooler"].up));
        a.all["Spooler"] = { true, true, false, 4, "", "" }; // it runs, though nobody could start it now
        const Json odd = part.look(off).now;
        REQUIRE((part.apply(off, odd).ok && a.all["Spooler"].start == 4 && !a.all["Spooler"].up));
        REQUIRE((part.restore(off, odd).ok && a.all["Spooler"].start == 4 && a.all["Spooler"].up));
        a.all["Spooler"].fixed = "own-service";
        UPDRAFT_COMPARE(part.look(off).state.why, std::string("own-service"));
        a.all["Spooler"] = { true, false, true, 2, "", "" };
        UPDRAFT_COMPARE(int(part.look(on).state.is), int(Is::Unknown));
    }

    // The service does not come up with the new file, so it gets the one it came up with.
    void aFileThatBreaksItsService()
    {
        Computer c;
        c.m.access.name = "windows";
        c.m.access.nt = true;
        c.m.access.all["web"] = { true, true, false, 2, "", "" };
        c.m.access.broken = "web";
        c.u.put(c.path("web.ini"), "good");
        legacy::FileSettings part(c.m, c.m.access, c.u.state());
        SystemItem i = item("file:web", R"({"path":"x","text":"bad","readers":0,"restart":"web"})", "windows");
        i.path = c.path("web.ini");
        const Json now = part.look(i).now;
        REQUIRE(part.keep(i, now).ok);
        const auto done = part.apply(i, now);
        REQUIRE((!done.ok && done.why == "restart: timeout"));
        UPDRAFT_COMPARE(c.read(c.path("web.ini")), std::string("good"));
    }

    void whoMayReadAFileOnNt()
    {
        for (const bool shut : { false, true })
        {
            const std::string all = NtRights::make(Readers::Everyone, shut),
                              admins = NtRights::make(Readers::Admins, shut);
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
        Computer c;
        c.m.access.name = "windows";
        c.m.access.nt = true;
        c.m.access.all["Spooler"] = { true, true, false, 2, "", "" };
        REQUIRE_MESSAGE(
            c.run(json(
                R"({"apply":"keep","services":{"print":{"system":"windows","service":"Spooler","state":"running"},"web":{"system":"windows","service":"W3SVC","state":"running"}}})")) ==
                Cli::Ok,
            c.why);
        SettingsBook book{ legacy::Charset::Name::Windows1252 };
        book.read(c.read(c.u.state() + "/" + OwnFile::kShown));
        const auto all = book.lines();
        const auto it = std::find_if(all.begin(), all.end(),
                                     [](const auto& l)
                                     {
                                         return l.name == "Operating system: Services";
                                     });
        REQUIRE(it != all.end());
        UPDRAFT_COMPARE(it->from, std::string("1 of 2 not in place"));
        book.choose(int(it - all.begin()));
        REQUIRE_MESSAGE(Text::contains(book.about(), "web: Not possible: there is no such service."), book.about());
    }

    // New settings that keep the computer from its server are undone, and so is what they did.
    void settingsThatFailAreUndone()
    {
        Computer c;
        c.u.put(c.path("motd"), "old");
        REQUIRE(c.run(Json(Json::Object{})) == Cli::Ok);
        SettingsKeeper k;
        k.offer({ SettingsSchema::Part::Protected, 1, "m", {}, Json().set("system", c.file("motd", "new")) });
        auto s = c.state();
        s.settings = k.dump();
        legacy::StateFile file(c.m, c.u.state());
        REQUIRE((file.save(s, &c.why) && k.onTrial()));
        c.run(Json(Json::Object{}));
        UPDRAFT_COMPARE(c.read(c.path("motd")), std::string("new"));

        for (int i = 0; i < SettingsKeeper::kStarts; ++i)
        {
            c.run(Json(Json::Object{}));
        }

        UPDRAFT_COMPARE(c.read(c.path("motd")), std::string("old"));
        REQUIRE(c.state().kept.empty());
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
