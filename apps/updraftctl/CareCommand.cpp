#include "CareCommand.h"

#include "FleetCommand.h"
#include "FleetProfile.h"

#include "updraft/base/Url.h"
#include "updraft/fleet/MachineTags.h"

#include <iostream>
#include <map>

using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::fleet::MachineTags;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;

const char* const kText =
    "usage: updraftctl fleet tag --server URL --token-file FILE (--machine ID ... | --where CONDITION | --tag TAG ...) [--add TAG ...] [--remove TAG ...]\n"
    "       updraftctl fleet note --server URL --token-file FILE --machine ID --text TEXT   (\"\" removes it)\n"
    "       updraftctl fleet except --server URL --token-file FILE [--rule ID --machine ID ... (--until YYYY-MM-DD --reason TEXT | --end)]   (without --rule: lists them)\n"
    "       updraftctl fleet forget ID ... --server URL [--token-file FILE]   (machines that are gone for good; needs an admin's sign-in)\n";

} // namespace

CommandLine CareCommand::options()
{
    CommandLine line("updraftctl fleet",
                     "Tags, notes and exceptions from rules on the fleet server, and machines that are gone");

    line.add({ "server", "url", "Fleet server base URL", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
        .add({ "machine", "id", "The machine (tag, except: repeatable)", "", {}, true })
        .add({ "where", "condition", "tag: the machines this condition holds for", "" })
        .add({ "tag", "tag", "tag: the machines that have this tag (repeatable)", "", {}, true })
        .add({ "add", "tag", "tag: give them this tag (repeatable)", "", {}, true })
        .add({ "remove", "tag", "tag: take this tag from them (repeatable)", "", {}, true })
        .add({ "text", "text", "note: the note, at most 500 characters", "" })
        .add({ "rule", "id", "except: the compliance rule", "" })
        .add({ "until", "day", "except: the last day the machine may fail it, at most a year ahead", "" })
        .add({ "reason", "text", "except: why, at most 300 characters", "" })
        .add({ "end", "", "except: end the exception now", "" })
        .positionals(1, 101, "tag|note|except|forget [ID...]");
    return line;
}

Json CareCommand::listOf(const std::vector<std::string>& v)
{
    return Json(Json::Array(v.begin(), v.end()));
}

bool CareCommand::owns(const std::string& verb)
{
    return verb == "tag" || verb == "note" || verb == "except" || verb == "forget";
}

int CareCommand::bad(const std::string& why)
{
    std::cerr << "error: " << why << "\n" << kText;
    return kUsage;
}

int CareCommand::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kFail;
}

int CareCommand::run(const std::vector<std::string>& args)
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

    using Handler = int (CareCommand::*)() const;

    static const std::map<std::string, Handler> kVerbs
    {
        {
            "tag",
            &CareCommand::tag
        },
        {
            "note",
            &CareCommand::note
        },
        {
            "except",
            &CareCommand::except
        },
        {
            "forget",
            &CareCommand::forget
        }
    };

    if (line.positional().size() > 1 && line.positional()[0] != "forget")
    {
        return bad("unexpected " + line.positional()[1]);
    }

    if (!FleetCommand::completeIds(&line, { "machine" }, &why))
    {
        return fail(why);
    }

    const CareCommand command(line);

    return (command.*kVerbs.at(line.positional()[0]))();
}

std::optional<Json> CareCommand::call(const std::string& method, const std::string& path, const Json& body,
                                      std::string* why) const
{
    const std::string server = m_p.value("server");

    return FleetCommand::call(server, FleetCommand::tokenFor(server, m_p.value("token-file")), method, path,
                              body.isNull() ? std::string() : body.dump(), why);
}

std::vector<std::string> CareCommand::chosen() const
{
    const std::string where = m_p.isSet("where") ? m_p.value("where") : MachineTags::condition(m_p.values("tag"));

    if (where.empty())
    {
        return m_p.values("machine");
    }

    std::string why;
    const std::string server = m_p.value("server");
    const auto found = FleetCommand::find(server, FleetCommand::tokenFor(server, m_p.value("token-file")), where, &why);

    if (!found)
    {
        fail(why);
        return {};
    }

    std::vector<std::string> ids;

    for (const Json& m : (*found)["machines"].array())
    {
        ids.push_back(m["id"].asString());
    }

    if (ids.empty())
    {
        fail("no machine matches");
    }

    return ids;
}

std::optional<std::string> CareCommand::firstInvalid(const std::vector<std::string>& tags)
{
    for (const std::string& tag : tags)
    {
        if (!MachineTags::valid(tag))
        {
            return tag;
        }
    }

    return std::nullopt;
}

int CareCommand::tag() const
{
    const auto add = m_p.values("add");
    const auto remove = m_p.values("remove");

    if (add.empty() && remove.empty())
    {
        return bad("tag needs --add TAG or --remove TAG");
    }

    if (int(m_p.isSet("machine")) + int(m_p.isSet("where")) + int(m_p.isSet("tag")) != 1)
    {
        return bad("choose the machines with one of --machine, --where, --tag");
    }

    for (const auto& list : { add, remove, m_p.values("tag") })
    {
        if (const auto invalid = firstInvalid(list))
        {
            return bad("\"" + *invalid + "\": " + MachineTags::kTagRule);
        }
    }

    const auto ids = chosen();

    if (ids.empty())
    {
        return kFail;
    }

    std::string why;
    if (!call("POST", "/admin/tags",
              Json().set("machines", listOf(ids)).set("add", listOf(add)).set("remove", listOf(remove)), &why))
    {
        return fail(why);
    }

    std::cout << "changed the tags of " << ids.size() << (ids.size() == 1 ? " machine\n" : " machines\n");
    return kOk;
}

int CareCommand::note() const
{
    const auto machines = m_p.values("machine");

    if (machines.size() != 1 || !m_p.isSet("text"))
    {
        return bad("note needs one --machine ID and --text TEXT");
    }

    if (!MachineTags::validNote(m_p.value("text")))
    {
        return bad("a note is at most 500 characters of plain text");
    }

    std::string why;
    if (!call("PUT", "/admin/machines/" + machines[0] + "/about", Json().set("note", m_p.value("text")), &why))
    {
        return fail(why);
    }

    std::cout << (m_p.value("text").empty() ? "removed the note\n" : "saved the note\n");
    return kOk;
}

int CareCommand::listExceptions() const
{
    std::string why;
    const auto answer = call("GET", "/admin/exceptions", {}, &why);

    if (!answer)
    {
        return fail(why);
    }

    if ((*answer)["exceptions"].size() == 0)
    {
        std::cout << "no exceptions\n";
    }

    for (const Json& e : (*answer)["exceptions"].array())
    {
        std::cout << e["rule"].asString() << "  " << e["machine"].asString() << "  until " << e["until"].asString()
                  << "  " << e["reason"].asString() << "  (" << e["by"].asString() << ")\n";
    }

    return kOk;
}

int CareCommand::except() const
{
    if (!m_p.isSet("rule") && !m_p.isSet("machine"))
    {
        return listExceptions();
    }

    const auto machines = m_p.values("machine");
    const bool end = m_p.isSet("end");

    if (!m_p.isSet("rule") || machines.empty())
    {
        return bad("except needs --rule ID and --machine ID");
    }

    if (end == (m_p.isSet("until") && m_p.isSet("reason")))
    {
        return bad("except needs --until YYYY-MM-DD and --reason TEXT, or --end");
    }

    const Json body = end ? Json() : Json().set("reason", m_p.value("reason")).set("until", m_p.value("until"));
    std::string why;
    for (const std::string& id : machines)
    {
        const std::string path = "/admin/exceptions/" + updraft::base::Url::percentEncode(m_p.value("rule")) + "/" +
                                 updraft::base::Url::percentEncode(id);
        if (!call(end ? "DELETE" : "PUT", path, body, &why))
        {
            return fail(id + ": " + why);
        }

        std::cout << id << (end ? ": exception ended\n" : ": excepted until " + m_p.value("until") + "\n");
    }

    return kOk;
}

int CareCommand::forget() const
{
    const std::vector<std::string> ids(m_p.positional().begin() + 1, m_p.positional().end());

    if (ids.empty())
    {
        return bad("forget needs a machine's ID");
    }

    std::string why;
    for (const std::string& id : ids)
    {
        if (!call("DELETE", "/admin/machines/" + updraft::base::Url::percentEncode(id), {}, &why))
        {
            return fail(id + ": " + why);
        }

        std::cout << id << ": forgotten\n";
    }

    return kOk;
}
