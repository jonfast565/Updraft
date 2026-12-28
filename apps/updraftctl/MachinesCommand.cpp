#include "MachinesCommand.h"

#include "FleetCommand.h"
#include "FleetProfile.h"
#include "NamedMachines.h"
#include "Question.h"
#include "TrustOption.h"

#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/model/Account.h"
#include "updraft/model/AccountCertificate.h"
#include "updraft/model/ApproverLabel.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/MachineName.h"
#include "updraft/model/Right.h"
#include "updraft/model/SystemReport.h"
#include "updraft/model/SystemWords.h"
#include "updraft/model/TrustFile.h"
#include "updraft/secret_store/MemoryStore.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <map>
#include <set>

using updraft::KeyFingerprint;
using updraft::SettingsSchema;
using updraft::SystemReport;
using updraft::SystemWords;
using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::base::Text;
using updraft::base::Time;
using updraft::MachineName;
using updraft::ApproverLabel;
using updraft::certs::EnrolledMachine;
using updraft::keys::KeyRing;
using updraft::keys::KnownFleet;
using updraft::keys::MachineDesk;
using updraft::keys::ApprovalKey;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;

const char* const kText =
    "usage: updraftctl fleet enrol-code [--uses N] [--days N] [--label TEXT] [--machine ID] [--old]    a code that machines join with, shown once\n"
    "       updraftctl fleet enrolled                               the machines that joined, and who vouched for them\n"
    "       updraftctl fleet vouch [ID ...] [--fingerprint HEX]     vouch that these keys and names are those machines'; without ID: all that joined with your codes\n"
    "       updraftctl fleet vouch ID --name NAME                   it was vouched for under another name, and this one is right\n"
    "       updraftctl fleet shut-out|let-in|join-again ID ...      join-again: it needs a new code\n"
    "       updraftctl fleet settings [ID]                          what the fleet decides, or what one machine gets and why\n"
    "       updraftctl fleet settings set (--all | --category role.kiosk | --group NAME | --machine ID) NAME=VALUE ...    NAME= leaves it to the machine again\n"
    "       updraftctl fleet settings order GROUP ...               the later group wins\n"
    "       updraftctl fleet settings approve                       with your own key: what the server may not approve\n"
    "       each with --server URL and your sign-in (fleet login) or --token-file FILE\n";

} // namespace

CommandLine MachinesCommand::options()
{
    CommandLine line("updraftctl fleet", "Machines that join, and their settings");

    line.add({ "server", "url", "Fleet server base URL", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
        .add(
        {
            "key", "file", "Your personal key (or UPDRAFT_APPROVAL_KEY; default: the one saved on this computer)", ""
        })
        .add({ "uses", "n", "enrol-code: for how many machines", "1" })
        .add({ "days", "n", "enrol-code: how long it can be used, at most 365", "7" })
        .add({ "label", "text", "enrol-code: what it is for", "" })
        .add({ "machine", "id", "enrol-code, settings set: only this machine", "" })
        .add({ "old", "", "enrol-code: for Windows 3.1 to 8.1, System 6 to Mac OS 9 or an old Mac OS X", "" })
        .add(
            {
                "fingerprint", "hex",
                "vouch: the one the machine itself shows (updraftd fingerprint), when it joined with somebody else's code",
                ""
            })
        .add({ "all", "", "settings set: for all machines", "" })
        .add({ "category", "category.value", "settings set: for the machines with this value", "" })
        .add(
            { "name", "name", "vouch: what the machine is called now, when it was vouched for under another name", "" })
        .add({ "group", "name", "settings set: for the machines of this host group", "" })
        .positionals(1, 200, "enrol-code|enrolled|vouch|shut-out|let-in|join-again|settings ...");
    TrustOption::add(&line);
    return line;
}

std::string MachinesCommand::standing(const EnrolledMachine& m)
{
    using S = EnrolledMachine::Standing;

    if (m.access != "open")
    {
        return m.access == "copied"  ? "two machines have this key: both must join again"
               : m.access == "again" ? "may join again"
                                     : "shut out";
    }

    if (m.standing == S::Vouched)
    {
        return "vouched for by " + m.byName;
    }

    if (m.standing == S::Broken)
    {
        return "NOT the key " + m.byName + " vouched for";
    }

    return m.standing == S::Fits ? "joined with your code: vouch"
                                 : "nobody vouched yet" + (m.note.empty() ? "" : " (" + m.note + ")");
}

std::string MachinesCommand::nameOf(const EnrolledMachine& m, const std::map<std::string, std::string>& called)
{
    const auto it = called.find(m.machine);

    return it == called.end() ? std::string() : it->second;
}

std::string MachinesCommand::nameNote(const EnrolledMachine& m, const std::map<std::string, std::string>& called)
{
    const std::string name = nameOf(m, called);

    if (name.empty())
    {
        return {};
    }

    if (m.standing != EnrolledMachine::Standing::Vouched || m.called(name))
    {
        return "  " + name;
    }

    return m.name.empty() ? "; its name \"" + name + "\" is not vouched for"
                          : " as \"" + m.name + "\", now called \"" + name + "\"";
}

std::shared_ptr<KeyRing> MachinesCommand::ringFor(const CommandLine& p, std::string* why)
{
    if (!p.isSet("key") && !std::getenv("UPDRAFT_APPROVAL_KEY"))
    {
        return std::shared_ptr<KeyRing>(std::shared_ptr<void>(), &KeyRing::shared());
    }

    const auto given = ApprovalKey::find(p.value("key"));

    if (!given.ok())
    {
        *why = given.error;

        return nullptr;
    }

    auto ring = std::make_shared<KeyRing>(std::make_shared<updraft::secret_store::MemoryStore>(), std::string());

    return ring->add(given.key, why) ? ring : nullptr;
}

bool MachinesCommand::withKey(std::string* why)
{
    m_fleet = TrustOption::fleet(m_p, TrustOption::fromServer(m_p.value("server")), why);

    if (!m_fleet)
    {
        return false;
    }

    m_ring = ringFor(m_p, why);

    if (!m_ring)
    {
        return false;
    }

    m_desk = std::make_unique<MachineDesk>(*m_ring, *m_fleet);
    return true;
}

bool MachinesCommand::owns(const std::string& v)
{
    return v == "enrol-code" || v == "enrolled" || v == "vouch" || v == "shut-out" || v == "let-in" ||
           v == "join-again" || v == "settings";
}

int MachinesCommand::bad(const std::string& why)
{
    std::cerr << "error: " << why << "\n" << kText;
    return kUsage;
}

int MachinesCommand::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kFail;
}

int MachinesCommand::run(const std::vector<std::string>& args)
{
    CommandLine line = options();

    std::string why;
    if (!line.parse(args, &why))
    {
        return bad(why);
    }

    if (line.helpRequested())
    {
        std::cout << kText << "\n" << line.helpText();
        return kOk;
    }

    FleetProfile::fill(&line);

    if (!line.isSet("server"))
    {
        return bad("--server is needed");
    }

    MachinesCommand command(line);
    const std::string verb = line.positional()[0];

    if (verb == "enrol-code")
    {
        return command.code();
    }

    if (verb == "enrolled")
    {
        return command.list();
    }

    if (verb == "vouch")
    {
        return command.vouch();
    }

    if (verb == "settings")
    {
        return command.settings();
    }

    return command.access(verb == "shut-out" ? "shut" : verb == "let-in" ? "open" : "again");
}

std::optional<Json> MachinesCommand::call(const std::string& method, const std::string& path, const Json& body,
                                          std::string* why) const
{
    const std::string server = m_p.value("server");

    return FleetCommand::call(server, FleetCommand::tokenFor(server, m_p.value("token-file")), method, path,
                              body.isNull() ? std::string() : body.dump(), why);
}

int MachinesCommand::code()
{
    MachineDesk::CodeFor what
    {
        0,
        0,
        m_p.value("label"),
        m_p.value("machine"),
        m_p.isSet("old")
    };

    std::int64_t uses = 0;
    std::int64_t days = 0;

    if (!Text::toInt64(m_p.value("uses"), &uses) || !Text::toInt64(m_p.value("days"), &days) || uses < 1 ||
        uses > 10000 || days < 1 || days > 365)
    {
        return bad("--uses is 1 to 10000, --days 1 to 365");
    }

    what.uses = int(uses);
    what.days = int(days);

    std::string why;

    if (!withKey(&why))
    {
        return fail(why);
    }

    const auto code = m_desk->newCode(what, Time::now(), &why);

    if (!code)
    {
        return fail(why);
    }

    if (!call("POST", "/admin/enrolment/codes", code->body, &why))
    {
        return fail(why);
    }

    std::cerr << "for " << uses << (uses == 1 ? " machine" : " machines") << ", until "
              << code->body["until"].asString() << "; it is not shown again:\n";
    std::cout << code->text << "\n";
    return kOk;
}

std::optional<std::map<std::string, std::string>> MachinesCommand::names(std::string* why) const
{
    const auto answer = call("GET", "/admin/machines", {}, why);

    if (!answer)
    {
        return std::nullopt;
    }

    std::map<std::string, std::string> all;

    for (const Json& m : (*answer)["machines"].array())
    {
        all[m["id"].asString()] = MachineName::reported(m);
    }

    return all;
}

int MachinesCommand::list()
{
    std::string why;

    if (!withKey(&why))
    {
        return fail(why);
    }

    const auto answer = call("GET", "/admin/enrolment", {}, &why);
    const auto called = answer ? names(&why) : std::nullopt;

    if (!called)
    {
        return fail(why);
    }

    for (const Json& c : (*answer)["codes"].array())
    {
        if (!c["ended"].asBool())
        {
            std::cout << "code " << c["hash"].asString().substr(0, 12) << "  " << c["used"].asInt() << " of "
                      << c["uses"].asInt() << " used, until " << c["until"].asString() << "  " << c["label"].asString()
                      << "\n";
        }
    }

    for (const EnrolledMachine& m : m_desk->read(*answer))
    {
        std::cout << m.machine << "  " << standing(m) << nameNote(m, *called)
                  << (m.asked.empty() ? "" : "; another key asked to join as this machine on " + m.asked) << "\n";
    }

    return kOk;
}

bool MachinesCommand::isNamed(const EnrolledMachine& machine, const std::vector<std::string>& named)
{
    const auto matches = [&](const std::string& start)
    {
        return start.size() >= 6 && machine.machine.starts_with(start);
    };

    return std::ranges::any_of(named, matches);
}

bool MachinesCommand::needsVouch(const EnrolledMachine& machine, const std::string& name)
{
    return machine.access == "open" &&
           (machine.standing != EnrolledMachine::Standing::Vouched || !machine.called(name));
}

std::string MachinesCommand::missing(const EnrolledMachine& machine, const std::string& name,
                                     const std::map<std::string, std::string>& called) const
{
    // vouched for, but under another name
    if (machine.standing == EnrolledMachine::Standing::Vouched)
    {
        return m_p.isSet("name") ? std::string()
                                 : machine.machine + nameNote(machine, called) +
                                       ". If that is right, vouch for it with --name \"" + name + "\"\n";
    }

    const bool sure = machine.standing == EnrolledMachine::Standing::Fits ||
                      (m_p.isSet("fingerprint") && m_p.value("fingerprint") == KeyFingerprint::of(machine.key));

    return sure
               ? std::string()
               : machine.machine +
                     ": it did not join with a code of yours. Compare its fingerprint (updraftd fingerprint) and give it with --fingerprint\n";
}

int MachinesCommand::vouch()
{
    std::string why;
    const std::vector<std::string> named(m_p.positional().begin() + 1, m_p.positional().end());

    if (!withKey(&why))
    {
        return fail(why);
    }

    const auto answer = call("GET", "/admin/enrolment", {}, &why);
    const auto called = answer ? names(&why) : std::nullopt;

    if (!called)
    {
        return fail(why);
    }

    if ((m_p.isSet("fingerprint") || m_p.isSet("name")) && named.size() != 1)
    {
        return bad("--fingerprint and --name go with one machine");
    }

    int done = 0;
    int left = 0;

    for (const EnrolledMachine& machine : m_desk->read(*answer))
    {
        const bool isMeant = named.empty() || isNamed(machine, named);
        const std::string name = nameOf(machine, *called);

        if (!isMeant || !needsVouch(machine, name))
        {
            continue;
        }

        if (m_p.isSet("name") && m_p.value("name") != name)
        {
            return fail(machine.machine + " is not called that: \"" + name + "\"");
        }

        if (const std::string gap = missing(machine, name, *called); !gap.empty())
        {
            ++left;
            std::cerr << (named.empty() ? std::string() : gap);
            continue;
        }

        const auto body = m_desk->vouch(machine, name, Time::now(), &why);
        if (!body || !call("POST", "/admin/machines/" + machine.machine + "/vouch", *body, &why))
        {
            return fail(why);
        }

        std::cout << "vouched for " << machine.machine << (name.empty() ? "" : "  " + name) << "\n";
        ++done;
    }

    if (!done)
    {
        std::cout << (left ? "nothing to vouch for with your codes; others are waiting\n" : "nothing to vouch for\n");
    }

    return named.empty() || done ? kOk : kFail;
}

std::vector<std::string> MachinesCommand::idsOf(const Json& machines, const std::string& given)
{
    std::vector<std::string> found;

    for (const Json& machine : machines.array())
    {
        const std::string& id = machine["machine"].asString();
        if (given.size() >= 6 && id.starts_with(given))
        {
            found.push_back(id);
        }
    }

    return found;
}

int MachinesCommand::access(const char* what)
{
    const std::vector<std::string> given(m_p.positional().begin() + 1, m_p.positional().end());

    if (given.empty())
    {
        return bad("name the machines");
    }

    std::string why;
    const auto answer = call("GET", "/admin/enrolment", {}, &why); // a machine may have joined and never reported

    if (!answer)
    {
        return fail(why);
    }

    for (const std::string& one : given)
    {
        const std::vector<std::string> found = idsOf((*answer)["machines"], one);

        if (found.size() != 1)
        {
            return fail(found.empty() ? "no machine is \"" + one + "\" (updraftctl fleet enrolled lists them)"
                                      : "\"" + one + "\" could be several machines");
        }

        if (!call("POST", "/admin/machines/" + found[0] + "/access", Json().set("access", what), &why))
        {
            return fail(why);
        }

        std::cout << found[0]
                  << (std::string(what) == "shut"   ? " is shut out\n"
                      : std::string(what) == "open" ? " is let in\n"
                                                    : " may join again, with a new code\n");
    }

    return kOk;
}

int MachinesCommand::settings()
{
    const std::vector<std::string> rest(m_p.positional().begin() + 1, m_p.positional().end());

    if (rest.empty())
    {
        return showSettings();
    }

    const std::vector<std::string> more(rest.begin() + 1, rest.end());

    if (rest[0] == "set")
    {
        return setSettings(more);
    }

    if (rest[0] == "order")
    {
        return order(more);
    }

    if (rest[0] == "approve" && more.empty())
    {
        return approveSettings();
    }

    return more.empty() ? showMachine(rest[0]) : bad("unexpected " + more[0]);
}

int MachinesCommand::showSettings()
{
    std::string why;
    const auto answer = call("GET", "/admin/machine-settings", {}, &why);

    if (!answer)
    {
        return fail(why);
    }

    if ((*answer)["layers"].size() == 0)
    {
        std::cout << "every machine goes by its own agent.json\n";
    }

    for (const Json& l : (*answer)["layers"].array())
    {
        std::cout << (l["scope"].asString() == "fleet" ? "all machines"
                                                       : l["scope"].asString() + " " + l["name"].asString())
                  << "   (" << l["by"].asString() << ", " << l["at"].asString() << ")\n";

        for (const auto* e : SettingsSchema::in(l["settings"]))
        {
            std::cout << "  " << e->path << " = " << SettingsSchema::at(l["settings"], e->path).dump() << "\n";
        }
    }

    if (const auto n = (*answer)["waiting"].asInt())
    {
        std::cout << n << " waiting for a person's approval: updraftctl fleet settings approve\n";
    }

    return kOk;
}

int MachinesCommand::showMachine(const std::string& given)
{
    std::string why;
    const std::string server = m_p.value("server");
    const auto ids =
        FleetCommand::machineIds(server, FleetCommand::tokenFor(server, m_p.value("token-file")), { given }, &why);
    const auto answer = ids ? call("GET", "/admin/machine-settings/machines/" + ids->front(), {}, &why) : std::nullopt;

    if (!answer)
    {
        return fail(why);
    }

    const Json& seen = (*answer)["seen"];
    std::vector<std::string> locks;

    for (const Json& l : seen["locks"].array())
    {
        locks.push_back(l.asString());
    }

    for (const auto& [path, v] : (*answer)["settings"].object())
    {
        std::cout << path << " = " << v["value"].dump() << "   from " << v["from"].asString()
                  << (SettingsSchema::locked(path, locks) ? "   LOCKED on the machine\n" : "\n");
    }

    for (const auto& [id, s] : SystemReport::statesFrom((*answer)["system"]).value_or(SystemReport::States{}))
    {
        std::cout << SystemWords::name(id) << ": " << SystemWords::line(s) << "\n";
    }

    for (const char* part : { "everyday", "protected" })
    {
        const Json& json = (*answer)["files"][part];
        const Json& no = seen["refused"][part];
        if (no.isObject())
        {
            std::cout << part << ": the machine did not keep them: " << no["why"].asString() << "\n";
        }
        else if (json.isObject() && !json["current"].asBool())
        {
            std::cout << part << ": the newest wait to be approved\n";
        }
        else if (json.isObject())
        {
            std::cout << part << ": "
                      << (seen[part] == json["serial"] ? seen["trial"].asBool() ? "being tried\n" : "in force\n"
                                                       : "on their way\n");
        }
    }

    return kOk;
}

Json MachinesCommand::listOf(const std::string& text)
{
    Json list = Json::Array{};

    for (const std::string& one : Text::split(text, ','))
    {
        if (!one.empty())
        {
            list.push(one);
        }
    }

    return list;
}

std::optional<Json> MachinesCommand::valueOf(const std::string& path, const std::string& text, std::string* why)
{
    const auto* found = SettingsSchema::find(path);

    if (!found)
    {
        *why = "there is no setting '" + path + "'";

        return std::nullopt;
    }

    using Type = SettingsSchema::Type;
    Json json;

    if (found->type == Type::Text || found->type == Type::Choice)
    {
        json = text;
    }
    else if (found->type == Type::Texts && !text.starts_with('['))
    {
        json = listOf(text);
    }
    else
    {
        json = Json::parse(text).value_or(Json());
    }

    *why = SettingsSchema::valueProblem(*found, json);

    return why->empty() ? std::optional(json) : std::nullopt;
}

int MachinesCommand::setSettings(const std::vector<std::string>& pairs)
{
    if (int(m_p.isSet("all")) + int(m_p.isSet("category")) + int(m_p.isSet("group")) + int(m_p.isSet("machine")) != 1)
    {
        return bad("say for whom: --all, --category CATEGORY.VALUE, --group NAME or --machine ID");
    }

    if (pairs.empty())
    {
        return bad("name at least one setting: NAME=VALUE");
    }

    std::string why;
    std::string name = m_p.isSet("category") ? m_p.value("category") : m_p.value("group");
    Json what = Json::Object{};

    for (const std::string& pair : pairs)
    {
        const auto eq = pair.find('=');

        if (eq == std::string::npos)
        {
            return bad("\"" + pair + "\" is not NAME=VALUE");
        }

        const std::string path = pair.substr(0, eq);
        const std::string text = pair.substr(eq + 1);

        if (!SettingsSchema::find(path))
        {
            return bad("there is no setting '" + path + "'");
        }

        const auto optional = text.empty() ? std::optional(Json()) : valueOf(path, text, &why);

        if (!optional)
        {
            return bad(why);
        }

        what.set(path, *optional);
    }

    if (m_p.isSet("machine"))
    {
        const std::string server = m_p.value("server");
        const auto ids = FleetCommand::machineIds(server, FleetCommand::tokenFor(server, m_p.value("token-file")),
                                                  { m_p.value("machine") }, &why);

        if (!ids)
        {
            return fail(why);
        }

        name = ids->front();
    }

    const char* scope = m_p.isSet("all")        ? "fleet"
                        : m_p.isSet("category") ? "category"
                        : m_p.isSet("group")    ? "group"
                                                : "machine";
    const auto answer =
        call("PUT", "/admin/machine-settings", Json().set("scope", scope).set("name", name).set("set", what), &why);

    if (!answer)
    {
        return fail(why);
    }

    std::cout << "saved; machines get it with their next report\n";

    if (const auto n = (*answer)["waiting"].asInt())
    {
        std::cout << n << " waiting for a person's approval: updraftctl fleet settings approve\n";
    }

    return kOk;
}

int MachinesCommand::order(const std::vector<std::string>& groups)
{
    std::string why;
    if (!call("PUT", "/admin/machine-settings", Json().set("order", Json(Json::Array(groups.begin(), groups.end()))),
              &why))
    {
        return fail(why);
    }

    std::cout << "saved\n";
    return kOk;
}

int MachinesCommand::approveSettings()
{
    std::string why;
    const std::string server = m_p.value("server");
    const auto answer = FleetCommand::callRaw(server, FleetCommand::tokenFor(server, m_p.value("token-file")), "GET",
                                              "/admin/machine-settings/waiting", {}, &why); // signed as it is
    const auto all = answer ? MachineDesk::waiting(*answer, &why) : std::nullopt;

    if (!all)
    {
        return fail(why);
    }

    if (all->empty())
    {
        std::cout << "nothing waits\n";
        return kOk;
    }

    std::cout << "You would approve:\n";

    const NamedMachines known = NamedMachines::read(m_p, { server, m_p.value("token-file") });

    const auto name = [&](const std::string& m)
    {
        return known.name(m);
    };

    for (const std::string& line : MachineDesk::describe(*all, name, all->size()))
    {
        std::cout << "  " << ApproverLabel::revealed(line) << "\n";
    }

    for (const std::string& line : MachineDesk::rest(*all, name, all->size()))
    {
        std::cout << ApproverLabel::revealed(line) << "\n";
    }

    std::set<std::string> told;
    for (const auto& w : *all)
    {
        if (const std::string doubt = known.doubt(w.file.machine); !doubt.empty() && told.insert(w.file.machine).second)
        {
            std::cout << ApproverLabel::revealed(w.file.machine.substr(0, 8) + " is " + name(w.file.machine)) << ": "
                      << doubt << "\n";
        }
    }

    // What waits is the server's word, and can differ from what it showed a moment ago: no yes before this has been
    // read.
    if (!Question::yes("Approve them?"))
    {
        return fail("not approved");
    }

    if (!withKey(&why))
    {
        return fail(why);
    }

    const auto body = m_desk->approve(*all, Time::now(), &why);
    if (!body || !call("POST", "/admin/machine-settings/signed", *body, &why))
    {
        return fail(why);
    }

    std::cout << "approved for " << all->size() << (all->size() == 1 ? " machine\n" : " machines\n");
    return kOk;
}
