// The settings of one machine as a person changes them: the names, the fields, and the one way its own file is written.
#include "Applied.h"
#include "support/File.h"
#include "support/Test.h"
#include "updraft/base/Text.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/OwnSettings.h"
#include "updraft/settings/SettingCheck.h"
#include "updraft/settings/SettingEditor.h"
#include "updraft/settings/SettingRow.h"
#include "updraft/settings/SettingRows.h"
#include "updraft/settings/SettingsEdit.h"
#include "updraft/settings/SettingWords.h"

#include <algorithm>
#include <set>

using namespace updraft;
using namespace updraft::settings;
using base::Json;
using Do = SettingsEdit::Do;

namespace
{

Json json(const std::string& text)
{
    std::string why;
    const auto parsed = Json::parse(text, &why);

    REQUIRE_MESSAGE(parsed, why);
    return *parsed;
}

SettingsKeeper fleetWith(const std::string& everyday, const std::string& protectedOnes = "")
{
    SettingsKeeper keeper;

    keeper.offer({ SettingsSchema::Part::Everyday, 1, "m", {}, json(everyday) });

    if (!protectedOnes.empty())
    {
        keeper.offer({ SettingsSchema::Part::Protected, 1, "m", {}, json(protectedOnes) });
    }

    return keeper;
}

Applied apply(
    const Json& own, const SettingsKeeper& fleet, std::vector<SettingsEdit::Change> changes,
    const OwnSettings::Parses& parses =
        [](const Json&, std::string*)
    {
        return true;
    })
{
    Applied applied;
    const auto text = OwnSettings::apply(own.dump(), fleet, { OwnSettings::version(own), std::move(changes) },
                                         { parses }, &applied.why);

    if (text)
    {
        applied.file = json(*text);
    }

    REQUIRE(text.has_value() == applied.why.empty());
    return applied;
}

const SettingsKeeper kNoFleet;

}

class TstOwnSettings
{
public:
    void everySettingHasANameAndAKnownSection()
    {
        std::set<std::string> seen;
        const auto& sections = SettingWords::sections();
        for (const auto* e : LocalSettings::all())
        {
            const auto words = SettingWords::of(e->path);

            CHECK_MESSAGE(!words.name.empty(), e->path);
            CHECK_MESSAGE(std::ranges::find(sections, words.section) != sections.end(), words.section);
            CHECK_MESSAGE(seen.insert(words.section + "/" + words.name).second, (words.section + "/" + words.name));

            if (LocalSettings::find(e->path))
            {
                CHECK_MESSAGE(!SettingsSchema::find(e->path), e->path);
            }

            const bool file = LocalSettings::find(e->path) && LocalSettings::find(e->path)->secret;
            if (e->type == SettingsSchema::Type::Object && !file && std::string(e->path) != "assigned")
            {
                CHECK_MESSAGE(SettingShape::of(e->path), e->path);
            }
        }

        for (const std::string& path : SettingShape::paths())
        {
            CHECK_MESSAGE(LocalSettings::any(path), path);
        }
    }

    // docs/agent-settings.md is where people look them up: one that isn't there exists for nobody.
    void everySettingIsInTheGuide()
    {
        ::updraft::test::File file(std::string(SETTINGS_DOC_PATH));

        REQUIRE_MESSAGE(file.open(::updraft::test::File::ReadOnly), "docs/agent-settings.md is missing");

        const std::string guide = std::string(file.readAll());

        const auto stands = [&](const std::string& path)
        {
            CHECK_MESSAGE(base::Text::contains(guide, '`' + path + '`'), ("not in docs/agent-settings.md: " + path));
        };

        for (const auto* entry : LocalSettings::all())
        {
            stands(entry->path);
        }

        for (const auto& hidden : LocalSettings::hidden())
        {
            stands(hidden.path);
        }
    }

    void aChangeLeavesTheRestAlone()
    {
        const Json own = json(
            R"({"unknown":{"x":[1]},"report":{"url":"https://f","live":["ws"],"telemetry":true},"scripts":{"enabled":false}})");
        const auto result = apply(own, kNoFleet,
                                  {
                                      { Do::Set, "scripts.enabled", true },
                                      { Do::Clear, "report.telemetry", {} },
                                      { Do::Set, "report.live", true }
                                  });

        REQUIRE(result.why.empty());
        REQUIRE(result.file ==
                json(R"({"unknown":{"x":[1]},"report":{"url":"https://f","live":["ws"]},"scripts":{"enabled":true}})"));
    }

    void anOldEditIsRefused()
    {
        std::string why;
        const Json own = json(R"({"scripts":{"enabled":false}})");

        const auto isAccepted = [](const Json&, std::string*)
        {
            return true;
        };

        REQUIRE(!OwnSettings::apply(own.dump(), kNoFleet, { "0", { { Do::Set, "scripts.enabled", true } } },
                                    { isAccepted }, &why));
        REQUIRE(why.find("meanwhile") != std::string::npos);
        REQUIRE(OwnSettings::version(own) != OwnSettings::version(json(R"({"scripts":{"enabled":true}})")));

        // A password can't be tried out against the version.
        REQUIRE(OwnSettings::version(json(R"({"proxy":"http://a:one@h:1"})")) ==
                OwnSettings::version(json(R"({"proxy":"http://a:two@h:1"})")));
    }

    void theFleetsSettingIsKeptAndGivenBack()
    {
        const auto fleet = fleetWith(R"({"scripts":{"enabled":true}})");
        const Json own = json(R"({"terminal":{"enabled":true}})");

        REQUIRE(apply(own, fleet, { { Do::Set, "scripts.enabled", false } }).why.find("the fleet decides") !=
                std::string::npos);

        const auto kept =
            apply(own, fleet, { { Do::Set, "scripts.enabled", false }, { Do::Keep, "scripts.enabled", {} } });

        REQUIRE(kept.why.empty());
        REQUIRE(fleet.over(kept.file)["scripts"]["enabled"] == Json(false));

        const auto back = apply(kept.file, fleet, { { Do::GiveBack, "scripts.enabled", {} } });

        REQUIRE(!back.file.contains("locks"));
        REQUIRE(fleet.over(back.file)["scripts"]["enabled"] == Json(true));
    }

    void aLockOnAGroupIsTakenApart()
    {
        const auto locks = OwnSettings::without({ "scripts", "terminal.enabled" }, "scripts.enabled");

        REQUIRE(!SettingsSchema::locked("scripts.enabled", locks));

        for (const char* still : { "scripts.interpreters", "scripts.max_output_kib", "terminal.enabled" })
        {
            REQUIRE_MESSAGE(SettingsSchema::locked(still, locks), still);
        }

        const auto all = OwnSettings::without({ "*" }, "scripts.enabled");

        for (const auto& e : SettingsSchema::entries())
        {
            if (std::string(e.path) != "declined")
            {
                REQUIRE_MESSAGE(SettingsSchema::locked(e.path, all) == (std::string(e.path) != "scripts.enabled"),
                                e.path);
            }
        }

        for (const auto& l : all)
        {
            REQUIRE(SettingsSchema::validLock(l));
        }
    }

    void whatTheAgentWouldNotTakeIsNotWritten()
    {
        const Json own = json(R"({"scripts":{"enabled":false}})");
        const auto fleet = fleetWith(R"({"desktop":{"enabled":true}})");

        // Alone it would do, but not with what the fleet has over it.
        const auto notBoth = [](const Json& c, std::string* why)
        {
            const bool both = c["scripts"]["enabled"].asBool() && c["desktop"]["enabled"].asBool();

            if (both)
            {
                *why = "not both";
            }

            return !both;
        };

        REQUIRE(apply(own, fleet, { { Do::Set, "scripts.enabled", true } }, notBoth).why == "not both");

        // A file that was wrong already can be repaired in steps, as long as it works with the fleet's.
        const auto needsDesktop = [](const Json& c, std::string* why)
        {
            const bool good = c["desktop"]["enabled"].asBool();

            if (!good)
            {
                *why = "no desktop";
            }

            return good;
        };

        REQUIRE(apply(own, fleet, { { Do::Set, "scripts.enabled", true } }, needsDesktop).why.empty());
        REQUIRE(apply(own, kNoFleet, { { Do::Set, "scripts.enabled", true } }, needsDesktop).why == "no desktop");
    }

    void whatIsNotForAWindowIsRefused()
    {
        const Json own = Json(Json::Object{});

        for (const char* path :
             { "report.url", "root_certificate", "state_dir", "ipc_name", "scope", "platform", "assigned" })
        {
            REQUIRE_MESSAGE(!apply(own, kNoFleet, { { Do::Set, path, "x" } }).why.empty(), path);
        }

        for (const char* path : { "locks", "enroll_code", "self_restart_command", "declined", "nonsense", "" })
        {
            std::string why;

            REQUIRE_MESSAGE(
                !SettingsEdit::parse(
                    Json()
                        .set("format", 1)
                        .set("base", "")
                        .set("changes", Json::Array{ Json().set("do", "set").set("path", path).set("value", "x") })
                        .dump(),
                    &why),
                path);
            REQUIRE(!why.empty());
        }

        REQUIRE(!apply(own, kNoFleet, { { Do::Set, "scripts.enabled", "yes" } }).why.empty());
        REQUIRE(!apply(own, kNoFleet, { { Do::Set, "downloads.dir", "relative" } }).why.empty());
    }

    void secretsStayInside()
    {
        const Json own = json(
            R"({"proxy":"http://anna:s%40cret@proxy:8080","github_token":"ghp_secret","source":{"authorization":"Bearer secret"},"netboot":{"windows":{"share_password":"secret"},"agent_config":{"enroll_code":"secret"}},
                                  "vms":{"proxmox":{"url":"https://p:8006","token":"u@r!n=secret"}},"enroll_code":"secret"})");
        std::vector<std::string> paths;

        for (const auto* e : LocalSettings::all())
        {
            paths.emplace_back(e->path);
        }

        const std::string seen = SettingRows::of(own, kNoFleet, paths, {}).toJson().dump();

        REQUIRE(seen.find("secret") == std::string::npos);
        REQUIRE(seen.find("cret") == std::string::npos);

        const Json proxy = LocalSettings::shown("proxy", own["proxy"]);

        REQUIRE(proxy["user"].asString() == "anna");

        Json moved = proxy;

        moved.set("host", "other");

        const auto result =
            apply(own, kNoFleet, { { Do::Set, "proxy", moved }, { Do::Set, "github_token", LocalSettings::kept() } });

        REQUIRE_MESSAGE(result.why.empty(), result.why);
        REQUIRE(result.file["proxy"].asString() == "http://anna:s%40cret@other:8080");
        REQUIRE(result.file["github_token"].asString() == "ghp_secret");
        REQUIRE(!apply(Json(Json::Object{}), kNoFleet, { { Do::Set, "proxy", moved } }).why.empty()); // nothing to keep

        const SettingsEdit edit
        {
            "",
            {
                { Do::Set, "github_token", "new" }
            }
        };

        REQUIRE(edit.words() == std::vector<std::string>{ "Where updates come from: GitHub token set" });
    }

    void rowsSayWhereAValueComesFrom()
    {
        using S = SettingRow::Source;
        const auto fleet = fleetWith(R"({"scripts":{"enabled":true,"max_output_kib":9},"terminal":{"enabled":true}})");
        const Json own = json(
            R"({"scripts":{"enabled":false},"terminal":{"enabled":false},"locks":["terminal"],"undo_window_hours":5})");

        const auto charset = [](const std::string&)
        {
            return Json(false);
        };

        const auto rows = SettingRows::of(
            own, fleet,
            { "scripts.enabled", "terminal.enabled", "undo_window_hours", "wake.send", "scripts.max_output_kib" },
            charset);

        const auto is = [&](const char* path, S source, const Json& value)
        {
            const auto* found = rows.find(path);

            REQUIRE_MESSAGE((found && found->source == source && found->value == value), path);
        };

        is("scripts.enabled", S::Fleet, true);
        is("terminal.enabled", S::Kept, false);
        is("undo_window_hours", S::Here, 5);
        is("wake.send", S::Default, false);
        is("scripts.max_output_kib", S::Fleet, 9);
        REQUIRE(rows.find("terminal.enabled")->lock == "terminal");
        REQUIRE(rows.find("terminal.enabled")->fleet == Json(true));

        const auto again = SettingRows::fromJson(json(rows.toJson().dump()));

        REQUIRE(again);
        REQUIRE(again->toJson() == rows.toJson());
    }

    void fieldsMakeWhatTheFileHas()
    {
        SettingEditor range(*LocalSettings::any("netboot.dhcp_range"),
                            LocalSettings::shown("netboot.dhcp_range", json(R"(["10.0.0.5","10.0.0.9"])")));

        REQUIRE(range.setPart("last", "10.0.0.300"));
        REQUIRE(!range.whyNot().empty());
        REQUIRE(range.setPart("last", "10.0.0.30"));
        REQUIRE(range.whyNot() == "");

        std::string why;

        REQUIRE(LocalSettings::stored("netboot.dhcp_range", range.value(), {}, &why) ==
                json(R"(["10.0.0.5","10.0.0.30"])"));

        SettingEditor proxy(*LocalSettings::any("proxy"), {});

        REQUIRE(!proxy.whyNot().empty());
        proxy.setPart("host", "p.example");
        proxy.setPart("port", "3128");
        proxy.setPart("user", "a b");
        proxy.setPart("password", "x:/@");
        REQUIRE(proxy.whyNot() == "");
        REQUIRE(LocalSettings::stored("proxy", proxy.value(), {}, &why).asString() ==
                "http://a%20b:x%3A%2F%40@p.example:3128");
        proxy.setPart("kind", "3");
        REQUIRE(LocalSettings::stored("proxy", proxy.value(), {}, &why).asString() == "none");

        SettingEditor token(*LocalSettings::any("github_token"), LocalSettings::kept());

        REQUIRE(token.kind() == SettingEditor::Kind::Secret);
        REQUIRE(token.isSet());
        REQUIRE(token.value().isNull());
        token.setText("ghp_1");
        REQUIRE(token.value().asString() == "ghp_1");

        SettingEditor products(*LocalSettings::any("products"), {}, SettingShape::For::OldClients);

        REQUIRE(products.add());
        REQUIRE(products.rows()[0].state == SettingEditor::State::Open);
        products.setPart("name", "acme");
        products.setPart("install_mode", "2");
        products.setDay("install_schedule.days", "tue", true);
        products.setDay("install_schedule.days", "mon", true);
        products.setPart("install_schedule.at", "02:30");
        REQUIRE(products.whyNot() == "");
        REQUIRE(
            products.value() ==
            json(R"([{"name":"acme","install_mode":"ask","install_schedule":{"at":"02:30","days":["mon","tue"]}}])"));
    }

    void addressesAreReadAsTheAgentDoes()
    {
        for (const char* good :
             { "10.0.0.5", "::1", "fe80::1", "2001:db8::8a2e:370:7334", "1:2:3:4:5:6:7:8", "::ffff:10.0.0.1", "1::" })
        {
            CHECK_MESSAGE(SettingCheck::address(good).empty(), good);
        }

        for (const char* bad :
        {
            "", "0.0.0.0", "::", "::ffff:0.0.0.0", "10.0.0", "10.0.0.256", "010.0.0.1", "10.0.0.5 ", "fe80::1%en0",
            "1:2:3:4:5:6:7", "1::2::3", "g::1", "12345::", ":::"
        })
        {
            CHECK_MESSAGE(!SettingCheck::address(bad).empty(), bad);
        }

        // folders as each system writes them
        for (const char* good : { "/srv/b", "C:\\b", "\\\\pc\\b", "Macintosh HD:b", "ADFS::HardDisc4.$.b" })
        {
            CHECK_MESSAGE(SettingCheck::folder(good).empty(), good);
        }

        for (const char* bad : { "", "b", "C:b", ":b", "https://b" })
        {
            CHECK_MESSAGE(!SettingCheck::folder(bad).empty(), bad);
        }

        CHECK(SettingCheck::folderOrNone("").empty());
    }
};

UPDRAFT_CASE(TstOwnSettings, everySettingHasANameAndAKnownSection)
UPDRAFT_CASE(TstOwnSettings, everySettingIsInTheGuide)
UPDRAFT_CASE(TstOwnSettings, aChangeLeavesTheRestAlone)
UPDRAFT_CASE(TstOwnSettings, anOldEditIsRefused)
UPDRAFT_CASE(TstOwnSettings, theFleetsSettingIsKeptAndGivenBack)
UPDRAFT_CASE(TstOwnSettings, aLockOnAGroupIsTakenApart)
UPDRAFT_CASE(TstOwnSettings, whatTheAgentWouldNotTakeIsNotWritten)
UPDRAFT_CASE(TstOwnSettings, whatIsNotForAWindowIsRefused)
UPDRAFT_CASE(TstOwnSettings, secretsStayInside)
UPDRAFT_CASE(TstOwnSettings, rowsSayWhereAValueComesFrom)
UPDRAFT_CASE(TstOwnSettings, fieldsMakeWhatTheFileHas)
UPDRAFT_CASE(TstOwnSettings, addressesAreReadAsTheAgentDoes)
