#include "CareCommand.h"
#include "Fleet.h"

#include "updraft/fleet/MachineTags.h"

#include <iostream>
#include <map>

using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::fleet::MachineTags;

namespace {
constexpr int kOk = 0, kFail = 1, kUsage = 2;

const char *const kText =
    "usage: updraftctl fleet tag --server URL --token T (--machine ID ... | --where CONDITION | --tag TAG ...) [--add TAG ...] [--remove TAG ...]\n"
    "       updraftctl fleet note --server URL --token T --machine ID --text TEXT   (\"\" removes it)\n";

CommandLine options()
{
    CommandLine p("updraftctl fleet", "Tags and notes on the fleet server");
    p.add({"server", "url", "Fleet server base URL", ""})
        .add({"token", "token", "Admin token (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)", ""})
        .add({"machine", "id", "The machine (tag: repeatable)", "", {}, true})
        .add({"where", "condition", "tag: the machines this condition holds for", ""})
        .add({"tag", "tag", "tag: the machines that have this tag (repeatable)", "", {}, true})
        .add({"add", "tag", "tag: give them this tag (repeatable)", "", {}, true})
        .add({"remove", "tag", "tag: take this tag from them (repeatable)", "", {}, true})
        .add({"text", "text", "note: the note, at most 500 characters", ""})
        .positionals(1, 1, "tag|note");
    return p;
}

Json listOf(const std::vector<std::string> &v) { return Json(Json::Array(v.begin(), v.end())); }
} // namespace

bool CareCommand::owns(const std::string &verb) { return verb == "tag" || verb == "note"; }

int CareCommand::bad(const std::string &why) { std::cerr << "error: " << why << "\n" << kText; return kUsage; }
int CareCommand::fail(const std::string &why) { std::cerr << "error: " << why << "\n"; return kFail; }

int CareCommand::run(const std::vector<std::string> &args)
{
    CommandLine p = options();
    std::string why;
    if (!p.parse(args, &why)) return bad(why);
    if (p.helpRequested()) { std::cout << kText << "\n" << p.helpText(); return kOk; }
    if (!p.isSet("server")) return bad("--server is needed");
    using Handler = int (CareCommand::*)() const;
    static const std::map<std::string, Handler> kVerbs{{"tag", &CareCommand::tag}, {"note", &CareCommand::note}};
    const CareCommand c(p);
    return (c.*kVerbs.at(p.positional()[0]))();
}

std::optional<Json> CareCommand::call(const std::string &method, const std::string &path, const Json &body, std::string *why) const
{
    const std::string server = m_p.value("server");
    return FleetCommand::call(server, FleetCommand::tokenFor(server, m_p.value("token")), method, path, body.isNull() ? std::string() : body.dump(), why);
}

std::vector<std::string> CareCommand::chosen() const
{
    const std::string where = m_p.isSet("where") ? m_p.value("where") : MachineTags::condition(m_p.values("tag"));
    if (where.empty()) return m_p.values("machine");
    std::string why;
    const std::string server = m_p.value("server");
    const auto r = FleetCommand::find(server, FleetCommand::tokenFor(server, m_p.value("token")), where, &why);
    if (!r) { fail(why); return {}; }
    std::vector<std::string> ids;
    for (const Json &m : (*r)["machines"].array()) ids.push_back(m["id"].asString());
    if (ids.empty()) fail("no machine matches");
    return ids;
}

int CareCommand::tag() const
{
    const auto add = m_p.values("add"), remove = m_p.values("remove");
    if (add.empty() && remove.empty()) return bad("tag needs --add TAG or --remove TAG");
    if (int(m_p.isSet("machine")) + int(m_p.isSet("where")) + int(m_p.isSet("tag")) != 1) return bad("choose the machines with one of --machine, --where, --tag");
    for (const auto &list : {add, remove, m_p.values("tag")})
        for (const std::string &t : list)
            if (!MachineTags::valid(t)) return bad("\"" + t + "\": " + MachineTags::kTagRule);
    const auto ids = chosen();
    if (ids.empty()) return kFail;
    std::string why;
    if (!call("POST", "/admin/tags", Json().set("machines", listOf(ids)).set("add", listOf(add)).set("remove", listOf(remove)), &why)) return fail(why);
    std::cout << "changed the tags of " << ids.size() << (ids.size() == 1 ? " machine\n" : " machines\n");
    return kOk;
}

int CareCommand::note() const
{
    const auto machines = m_p.values("machine");
    if (machines.size() != 1 || !m_p.isSet("text")) return bad("note needs one --machine ID and --text TEXT");
    if (!MachineTags::validNote(m_p.value("text"))) return bad("a note is at most 500 characters of plain text");
    std::string why;
    if (!call("PUT", "/admin/machines/" + machines[0] + "/about", Json().set("note", m_p.value("text")), &why)) return fail(why);
    std::cout << (m_p.value("text").empty() ? "removed the note\n" : "saved the note\n");
    return kOk;
}
