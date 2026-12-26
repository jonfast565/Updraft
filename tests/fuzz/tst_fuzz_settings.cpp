// Mutation fuzzing of what an administrator's process reads from a window: the changes of settings. Fixed seeds; nothing may crash, or be
// written that the tables don't know.
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/OwnSettings.h"
#include "updraft/settings/SettingEditor.h"
#include "updraft/settings/SettingRows.h"

#include "Test.h"
#include "TextOps.h"
#include "Utility.h"

using namespace updraft;
using namespace updraft::settings;
using base::Json;

#include "FuzzSupport.h"

class TstFuzzSettings {
public:
    void editsReadWholeOrNot()
    {
        test::Random rng(0x5E71);
        const Json own = *Json::parse(R"({"keep":{"me":1},"report":{"url":"https://f"},"state_dir":"/var/x","locks":["terminal"],"proxy":"http://a:b@c:1"})");
        const std::string seed = Json::parse(R"({"format":1,"base":"","changes":[{"do":"set","path":"proxy","value":{"kind":"http","host":"h","port":1,"user":"u","password":{"kept":true}}},{"do":"set","path":"netboot.dhcp_range","value":{"first":"10.0.0.1","last":"10.0.0.2"}},
            {"do":"set","path":"products","value":[{"name":"a","channel":"stable"}]},{"do":"set","path":"vms.networks","value":{"lab":{"utm":"shared"}}},{"do":"clear","path":"machine_id"},{"do":"keep","path":"scripts.enabled"},{"do":"give-back","path":"terminal.enabled"}]})")->set("base", OwnSettings::version(own)).dump();
        std::string why;
        REQUIRE_MESSAGE(SettingsEdit::parse(seed, &why), why);
        int written = 0;
        for (int i = 0; i < kTextIters; ++i) {
            why.clear();
            const auto e = SettingsEdit::parse(mutate(rng, seed), &why);
            if (!e) { REQUIRE(!why.empty()); continue; }
            REQUIRE(SettingsEdit::parse(e->dump(), &why)->dump() == e->dump());
            const auto text = OwnSettings::apply(own.dump(), SettingsKeeper(), *e, {[](const Json &, std::string *) { return true; }}, &why);
            if (!text) { REQUIRE(!why.empty()); continue; }
            ++written;
            const auto now = Json::parse(*text);
            REQUIRE(now);
            REQUIRE(((*now)["keep"] == own["keep"] && (*now)["report"] == own["report"] && (*now)["state_dir"] == own["state_dir"]));
        }
        REQUIRE(written > 0);
    }

    // Every form takes any value of the file, shows it, and lets its fields be filled with anything.
    void formsTakeAnyValue()
    {
        test::Random rng(0x5E72);
        const std::string seed = R"([{"name":"a","kind":"http","host":"h","file":"/x.raw","days":["mon"],"start":"22:00","serve":{"enabled":true,"bind":"10.0.0.1"},"from":["http://a"],"package":{"name":"p"}},"text",5,null])";
        for (int i = 0; i < kTextIters / 3; ++i) {
            const auto v = Json::parse(mutate(rng, seed));
            if (!v) continue;
            for (const auto *e : LocalSettings::all()) for (const Json &value : {*v, (*v)[0], (*v)[1], (*v)[2]}) {
                SettingEditor form(*e, LocalSettings::shown(e->path, value));
                form.add();
                for (const auto &f : form.fields()) form.setPart(f.key, mutate(rng, "1:2.3"));
                form.rows();
                const Json made = form.value();
                if (!made.isNull()) { std::string why; LocalSettings::stored(e->path, made, value, &why); }
            }
        }
    }
};

UPDRAFT_CASE(TstFuzzSettings, editsReadWholeOrNot)
UPDRAFT_CASE(TstFuzzSettings, formsTakeAnyValue)
