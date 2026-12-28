// Mutation fuzzing of what an administrator's process reads from a window: the changes of settings. Fixed seeds;
// nothing may crash, or be written that the tables don't know.
#include "FuzzSupport.h"
#include "support/Random.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "updraft/model/SystemItem.h"
#include "updraft/model/SystemItems.h"
#include "updraft/model/SystemRecord.h"
#include "updraft/model/SystemReport.h"
#include "updraft/model/SystemState.h"
#include "updraft/model/SystemWords.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/OwnSettings.h"
#include "updraft/settings/SettingEditor.h"
#include "updraft/settings/SettingRow.h"
#include "updraft/settings/SettingRows.h"
#include "updraft/settings/SettingsEdit.h"

using namespace updraft;
using namespace updraft::settings;
using base::Json;

class TstFuzzSettings
{
public:
    void editsReadWholeOrNot()
    {
        test::Random rng(0x5E71);
        const Json own = *Json::parse(
            R"({"keep":{"me":1},"report":{"url":"https://f"},"state_dir":"/var/x","locks":["terminal"],"proxy":"http://a:b@c:1"})");
        const std::string seed =
            Json::parse(
                R"({"format":1,"base":"","changes":[{"do":"set","path":"proxy","value":{"kind":"http","host":"h","port":1,"user":"u","password":{"kept":true}}},{"do":"set","path":"netboot.dhcp_range","value":{"first":"10.0.0.1","last":"10.0.0.2"}},
            {"do":"set","path":"products","value":[{"name":"a","channel":"stable"}]},{"do":"set","path":"vms.networks","value":{"lab":{"utm":"shared"}}},{"do":"clear","path":"machine_id"},{"do":"keep","path":"scripts.enabled"},{"do":"give-back","path":"terminal.enabled"}]})")
                ->set("base", OwnSettings::version(own))
                .dump();
        std::string why;

        REQUIRE_MESSAGE(SettingsEdit::parse(seed, &why), why);

        int written = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            why.clear();

            const auto edit = SettingsEdit::parse(mutate(rng, seed), &why);

            if (!edit)
            {
                REQUIRE(!why.empty());
                continue;
            }

            REQUIRE(SettingsEdit::parse(edit->dump(), &why)->dump() == edit->dump());

            const auto isAccepted = [](const Json&, std::string*)
            {
                return true;
            };

            const auto text = OwnSettings::apply(own.dump(), SettingsKeeper(), *edit, { isAccepted }, &why);

            if (!text)
            {
                REQUIRE(!why.empty());
                continue;
            }

            ++written;

            const auto now = Json::parse(*text);

            REQUIRE(now);
            REQUIRE(((*now)["keep"] == own["keep"] && (*now)["report"] == own["report"] &&
                     (*now)["state_dir"] == own["state_dir"]));
        }

        REQUIRE(written > 0);
    }

    // Every form takes any value of the file, shows it, and lets its fields be filled with anything.
    void formsTakeAnyValue()
    {
        test::Random rng(0x5E72);
        const std::string seed =
            R"([{"name":"a","kind":"http","host":"h","file":"/x.raw","days":["mon"],"start":"22:00","serve":{"enabled":true,"bind":"10.0.0.1"},"from":["http://a"],"package":{"name":"p"}},"text",5,null])";
        for (int i = 0; i < kTextIters / 3; ++i)
        {
            const auto parsed = Json::parse(mutate(rng, seed));

            if (!parsed)
            {
                continue;
            }

            for (const auto* entry : LocalSettings::all())
            {
                for (const Json& value : { *parsed, (*parsed)[0], (*parsed)[1], (*parsed)[2] })
                {
                    fillForm(rng, *entry, value);
                }
            }
        }
    }

    // The server reads this from machines, and the console and updraftctl from the server.
    void theSystemsReportsReadWholeOrNot()
    {
        test::Random rng(0x5E74);
        const std::string seed =
            R"({"at":"2026-12-26T10:00:00Z","states":{"firewall":{"state":"in-place"},"service:web":{"state":"failed","why":"no-service"},"file:motd":{"state":"differs"}},"events":[{"id":"file:motd","what":"put-back"},{"id":"registry:a","what":"undone","why":"x"}]})";

        REQUIRE(SystemReport::read(*Json::parse(seed)));

        const Json said = SystemReport::toJson(
            { { "firewall", { SystemState::Is::Failed, "cannot open '/etc/secret': C:\\a no-rule: sshd (22/tcp)" } } });

        UPDRAFT_COMPARE(said["firewall"]["why"].asString(),
                        std::string("cannot open ... ... no-rule: sshd (22/tcp)")); // no paths

        int taken = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto parsed = Json::parse(mutate(rng, seed));
            const auto report = parsed ? SystemReport::read(*parsed) : std::nullopt;

            if (!report)
            {
                continue;
            }

            ++taken;
            REQUIRE((report->states.size() <= SystemReport::kMostStates &&
                     report->events.size() <= SystemReport::kMostEvents));

            for (const auto& [id, state] : report->states)
            {
                REQUIRE((SystemReport::validId(id) && state.why.size() <= 3 * SystemReport::kMostWhy));
                SystemWords::name(id);
                SystemWords::line(state);
            }

            for (const auto& e : report->events)
            {
                REQUIRE((SystemReport::validId(e.id) && SystemReport::tells(e.what)));
            }

            const auto again = SystemReport::read(report->toJson());

            REQUIRE((again && again->toJson().dump() == report->toJson().dump()));
            report->facts();
        }

        REQUIRE(taken > 0);
    }

    // What is read keeps to its limits, and what is refused has a reason.
    void theSystemsItemsReadWholeOrNot()
    {
        test::Random rng(0x5E73);
        const std::string seed =
            R"({"apply":"keep","firewall":"on","screen_lock":"10","updates":"leave","give_back":["updates"],"services":{"web":{"system":"linux","service":"nginx","state":"running"},"gone":{"leave":true}},
            "files":{"motd":{"system":"windows","path":"C:\\a\\b.ini","text":"x\n","readers":"admins","restart":"a"}},"registry":{"t":{"key":"SOFTWARE\\Example","name":"D","type":"dword","value":"1"}},
            "preferences":{"w":{"file":"com.example.w","key":"S","type":"yesno","value":"yes"}}})";
        std::string why;

        REQUIRE_MESSAGE(SystemItems::parse(*Json::parse(seed), &why), why);

        int read = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto parsed = Json::parse(mutate(rng, seed));

            if (!parsed)
            {
                continue;
            }

            why.clear();

            const auto items = SystemItems::parse(*parsed, &why);

            if (!items)
            {
                REQUIRE(!why.empty());
                continue;
            }

            ++read;

            for (const SystemItem& item : items->items)
            {
                if (item.kind == SystemItem::Kind::File)
                {
                    REQUIRE(SystemItems::pathProblem(item.system, item.path).empty());
                }

                if (item.kind == SystemItem::Kind::Registry)
                {
                    REQUIRE(SystemItems::registryKeyProblem(item.path).empty());
                }
            }
        }

        REQUIRE(read > 0);
    }

    // A damaged record is read as far as it goes, and what was read is written the same again.
    void aDamagedRecordIsNoTrouble()
    {
        test::Random rng(0x5E74);
        SystemRecord record;
        SystemItem item;
        item.name = "firewall";

        record.begin(item, false, 1000);
        record.mayPutBack("firewall", 1001);

        const std::string seed = record.dump();

        REQUIRE(!seed.empty());

        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string once = SystemRecord::parse(mutate(rng, seed)).dump();

            REQUIRE(SystemRecord::parse(once).dump() == once);
        }
    }

private:
    static void fillForm(test::Random& rng, const SettingEditor::Entry& entry, const Json& value)
    {
        SettingEditor form(entry, LocalSettings::shown(entry.path, value));

        form.add();

        for (const auto& field : form.fields())
        {
            form.setPart(field.key, mutate(rng, "1:2.3"));
        }

        form.rows();

        const Json made = form.value();
        if (!made.isNull())
        {
            std::string why;

            LocalSettings::stored(entry.path, made, value, &why);
        }
    }
};

UPDRAFT_CASE(TstFuzzSettings, theSystemsItemsReadWholeOrNot)
UPDRAFT_CASE(TstFuzzSettings, aDamagedRecordIsNoTrouble)
UPDRAFT_CASE(TstFuzzSettings, editsReadWholeOrNot)
UPDRAFT_CASE(TstFuzzSettings, formsTakeAnyValue)
UPDRAFT_CASE(TstFuzzSettings, theSystemsReportsReadWholeOrNot)
