#include "AssignCommand.h"

#include "Chooser.h"
#include "FleetCommand.h"
#include "FleetProfile.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/AuditEntry.h"
#include "updraft/model/SoftwareOffer.h"

#include <iostream>
#include <map>

using updraft::SoftwareOffer;
using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::base::Text;
using updraft::fleet::AuditEntry;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;
const std::string kAssignments = "/admin/assignments";
const std::string kRequests = "/admin/software-requests";
const char* const kText =
    "usage: updraftctl fleet assign                                  which software is put on which machines\n"
    "       updraftctl fleet assign show NUMBER                       and what became of it on each of them\n"
    "       updraftctl fleet assign add PACKAGE ...|--collection ID (--all | --group G ... --tag T ... --smart-group S ... --machine ID ...)\n"
    "                                   [--except-group G ... --except-tag T ... --except-smart-group S ... --except-machine ID ...]\n"
    "                                   [--standing [--required]]     once for current matches; standing: also for those that match later;\n"
    "                                                                 required: nobody there can remove it\n"
    "       updraftctl fleet assign confirm|retry|end NUMBER           confirm: also the many that newly match; end: what is installed stays\n"
    "       updraftctl fleet requests                                 what people at machines asked for\n"
    "       updraftctl fleet requests approve|deny NUMBER\n"
    "       each with --server URL and your sign-in (fleet login); changes need an admin\n";

constexpr Chooser kChoosers[] =
{
    {
        "group",
        "groups"
    },
    {
        "tag",
        "tags"
    },
    {
        "smart-group",
        "smart"
    },
    {
        "machine",
        "machines"
    }
};

}

CommandLine AssignCommand::options()
{
    CommandLine line("updraftctl fleet", "Software for machines, and requests for it");

    line.add({ "server", "url", "Fleet server base URL", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
        .add({ "collection", "id", "add: the packages of this collection, as it is now and later", "" })
        .add({ "all", "", "add: all machines", "" })
        .add({ "standing", "", "add: also for machines that match later", "" })
        .add({ "required", "", "add --standing: it stays, and comes back", "" })
        .add({ "yes", "", "do not ask", "" });

    for (const Chooser& c : kChoosers)
    {
        line.add(
            { c.option, "id", std::string("add: the machines of this ") + c.option + " (repeatable)", "", {}, true });
        line.add({ std::string("except-") + c.option, "id", "add: but not these (repeatable)", "", {}, true });
    }

    line.positionals(1, 500, "assign|requests [show|add|confirm|retry|end|approve|deny ...]");
    return line;
}

std::string AssignCommand::machines(std::int64_t n)
{
    return n == 1 ? "1 machine" : std::to_string(n) + " machines";
}

std::string AssignCommand::joined(const Json& list)
{
    std::vector<std::string> all;

    for (const Json& one : list.array())
    {
        all.push_back(one.asString());
    }

    return Text::join(all, ", ");
}

bool AssignCommand::number(const std::string& s)
{
    std::int64_t n = 0;

    return Text::toInt64(s, &n) && n > 0;
}

bool AssignCommand::owns(const std::string& verb)
{
    return verb == "assign" || verb == "requests";
}

int AssignCommand::bad(const std::string& why)
{
    std::cerr << "error: " << why << "\n" << kText;
    return kUsage;
}

int AssignCommand::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kFail;
}

std::optional<int> AssignCommand::readArguments(const std::vector<std::string>& args, CommandLine* line)
{
    std::string why;

    if (!line->parse(args, &why))
    {
        return bad(why);
    }

    if (line->helpRequested())
    {
        std::cout << kText << "\n" << line->helpText();
        return kOk;
    }

    FleetProfile::fill(line);

    if (!line->isSet("server"))
    {
        return bad("--server is needed");
    }

    if (!FleetCommand::completeIds(line, { "machine", "except-machine" }, &why))
    {
        return fail(why);
    }

    return std::nullopt;
}

int AssignCommand::run(const std::vector<std::string>& args)
{
    CommandLine line = options();

    if (const auto code = readArguments(args, &line))
    {
        return *code;
    }

    const AssignCommand command(line);

    return line.positional()[0] == "requests" ? command.runRequests() : command.runAssign();
}

int AssignCommand::runRequests() const
{
    if (m_args.empty())
    {
        return requests();
    }

    const bool good = m_args.size() == 2 && (m_args[0] == "approve" || m_args[0] == "deny") && number(m_args[1]);

    return good ? answer(m_args[1], m_args[0] == "approve") : bad("say approve or deny, and the number of the request");
}

int AssignCommand::runAssign() const
{
    if (m_args.empty())
    {
        return list();
    }

    if (m_args[0] == "add")
    {
        return add({ m_args.begin() + 1, m_args.end() });
    }

    using Verb = int (AssignCommand::*)(const std::string&) const;

    static const std::map<std::string, Verb> kVerbs
    {
        {
            "show",
            &AssignCommand::show
        },
        {
            "confirm",
            &AssignCommand::confirm
        },
        {
            "retry",
            &AssignCommand::retry
        },
        {
            "end",
            &AssignCommand::end
        }
    };

    const auto it = kVerbs.find(m_args[0]);

    if (it == kVerbs.end())
    {
        return bad("unknown: assign " + m_args[0]);
    }

    return m_args.size() == 2 && number(m_args[1]) ? (this->*it->second)(m_args[1])
                                                   : bad(m_args[0] + " needs the number of an assignment");
}

std::optional<Json> AssignCommand::call(const std::string& method, const std::string& path, const Json& body,
                                        std::string* why) const
{
    const std::string server = m_p.value("server");

    return FleetCommand::call(server, FleetCommand::tokenFor(server, m_p.value("token-file")), method, path,
                              body.isNull() ? std::string() : body.dump(), why);
}

bool AssignCommand::agreed(const std::string& question) const
{
    std::cout << question;

    if (m_p.isSet("yes"))
    {
        std::cout << "\n";
        return true;
    }

    std::cout << " Go on? [y/N] " << std::flush;

    std::string typed;

    return std::getline(std::cin, typed) && (typed == "y" || typed == "yes");
}

std::string AssignCommand::who(const Json& target)
{
    const auto part = [](const Json& p)
    {
        std::vector<std::string> all;

        if (p["all"].asBool())
        {
            all.push_back("all machines");
        }

        for (const Chooser& c : kChoosers)
        {
            if (p[c.key].size() > 0)
            {
                all.push_back(std::string(c.option) + " " + joined(p[c.key]));
            }
        }

        return Text::join(all, "; ");
    };

    return part(target) + (target["except"].size() > 0 ? ", but not " + part(target["except"]) : "");
}

std::string AssignCommand::what(const Json& a)
{
    const std::string packages = joined(a["packages"]);
    const std::string collection = a["collection"].asString();

    return (collection.empty() ? packages : "collection " + collection + " (" + packages + ")") + "   for " +
           who(a["target"]) + "   " +
           (a["required"].asBool()   ? "required"
            : a["standing"].asBool() ? "standing"
                                     : "once");
}

int AssignCommand::list() const
{
    std::string why;
    const auto answer = call("GET", kAssignments, {}, &why);

    if (!answer)
    {
        return fail(why);
    }

    if ((*answer)["assignments"].size() == 0)
    {
        std::cout << "nothing is assigned\n";
    }

    for (const Json& a : (*answer)["assignments"].array())
    {
        std::cout << a["id"].asInt() << "   " << what(a) << "\n    " << machines(a["machines"].asInt()) << ": "
                  << a["has"].asInt() << " have it, " << a["missing"].asInt() << " not yet, " << a["unknown"].asInt()
                  << " don't tell\n";

        if (const auto asks = a["asks"].asInt(); asks > 0)
        {
            std::cout << "    " << asks << " more would get it: updraftctl fleet assign confirm " << a["id"].asInt()
                      << "\n";
        }
    }

    return kOk;
}

int AssignCommand::show(const std::string& id) const
{
    std::string why;
    const auto answer = call("GET", kAssignments + "/" + id, {}, &why);

    if (!answer)
    {
        return fail(why);
    }

    std::cout << what(*answer) << "\n";

    bool untold = false;

    for (const Json& r : (*answer)["rows"].array())
    {
        const std::string& state = r["state"].asString();
        const std::string& reason = r["why"].asString();

        untold = untold || state == "unknown";
        std::cout << "  " << r["machine"].asString().substr(0, 12) << "   " << r["package"].asString() << "   "
                  << (state == "has"       ? "installed"
                      : state == "unknown" ? "can't tell"
                      : reason.empty()     ? "on its way"
                                           : SoftwareOffer::text(reason))
                  << "\n";
    }

    if (untold)
    {
        std::cout
            << "A machine tells with report.software on: updraftctl fleet settings set --all report.software=true\n";
    }

    return kOk;
}

Json AssignCommand::target() const
{
    const auto lists = [this](const std::string& prefix)
    {
        Json object = Json::Object{};

        for (const Chooser& c : kChoosers)
        {
            if (const auto values = m_p.values(prefix + c.option); !values.empty())
            {
                object.set(c.key, Json(Json::Array(values.begin(), values.end())));
            }
        }

        return object;
    };

    Json json = lists("");

    if (m_p.isSet("all"))
    {
        json.set("all", true);
    }

    if (json.size() == 0)
    {
        return {};
    }

    if (Json except = lists("except-"); except.size() > 0)
    {
        json.set("except", std::move(except));
    }

    return json;
}

int AssignCommand::add(const std::vector<std::string>& packages) const
{
    const Json json = target();

    if (packages.empty() != m_p.isSet("collection"))
    {
        return bad("name packages, or one --collection");
    }

    if (json.isNull())
    {
        return bad("say which machines: --all, --group, --tag, --smart-group or --machine");
    }

    if (m_p.isSet("required") && !m_p.isSet("standing"))
    {
        return bad("--required needs --standing");
    }

    std::string why;
    const auto seen = call("POST", kAssignments + "/preview", Json().set("target", json), &why);

    if (!seen)
    {
        return fail(why);
    }

    const auto result = std::int64_t((*seen)["machines"].size());
    const auto unsure = (*seen)["undetermined"].asInt();

    std::cout << (m_p.isSet("collection") ? "Collection " + m_p.value("collection") : Text::join(packages, ", "))
              << " for " << who(json) << "\n";

    if (!agreed("It reaches " + machines(result) +
                (unsure > 0 ? ", and can't tell for " + std::to_string(unsure) : "") + "."))
    {
        return fail("nothing was assigned");
    }

    Json body = Json()
                    .set("target", json)
                    .set("standing", m_p.isSet("standing"))
                    .set("required", m_p.isSet("required"))
                    .set("reach", result);

    if (packages.empty())
    {
        body.set("collection", m_p.value("collection"));
    }
    else
    {
        body.set("packages", Json(Json::Array(packages.begin(), packages.end())));
    }

    const auto made = call("POST", kAssignments, body, &why);

    if (!made)
    {
        return fail(why);
    }

    std::cout << "assigned: number " << (*made)["id"].asInt() << "\n";
    return kOk;
}

int AssignCommand::confirm(const std::string& id) const
{
    std::string why;
    const auto answer = call("GET", kAssignments + "/" + id, {}, &why);

    if (!answer)
    {
        return fail(why);
    }

    const std::int64_t n = (*answer)["asks"].asInt();

    if (n == 0)
    {
        std::cout << "nothing waits\n";
        return kOk;
    }

    std::cout << what(*answer) << "\n";

    if (!agreed("It would reach " + machines(n) + " more."))
    {
        return fail("not confirmed");
    }

    const auto otherAnswer = call("POST", kAssignments + "/" + id + "/confirm", Json().set("reach", n), &why);

    if (!otherAnswer)
    {
        return fail(why);
    }

    std::cout << "confirmed for " << machines((*otherAnswer)["machines"].asInt()) << "\n";
    return kOk;
}

int AssignCommand::retry(const std::string& id) const
{
    std::string why;
    const auto answer = call("POST", kAssignments + "/" + id + "/retry", Json(Json::Object{}), &why);

    if (!answer)
    {
        return fail(why);
    }

    std::cout << "tries again on " << machines((*answer)["machines"].asInt()) << "\n";
    return kOk;
}

int AssignCommand::end(const std::string& id) const
{
    std::string why;
    if (!call("DELETE", kAssignments + "/" + id, {}, &why))
    {
        return fail(why);
    }

    std::cout << "ended: what is installed stays\n";
    return kOk;
}

int AssignCommand::requests() const
{
    std::string why;
    const std::string server = m_p.value("server");
    const auto answer = FleetCommand::callRaw(server, FleetCommand::tokenFor(server, m_p.value("token-file")), "GET",
                                              kRequests, {}, &why); // the notes have line breaks

    if (!answer)
    {
        return fail(why);
    }

    if ((*answer)["requests"].size() == 0)
    {
        std::cout << "nobody asked for anything\n";
    }

    for (const Json& q : (*answer)["requests"].array())
    {
        std::cout << q["id"].asInt() << "   " << q["package"].asString() << "   for machine "
                  << q["machine"].asString().substr(0, 12) << "   " << q["at"].asString()
                  << (q["note"].asString().empty()
                          ? ""
                          : "\n    " + AuditEntry::clean(Text::replaceAll(q["note"].asString(), "\n", " "), 300))
                  << "\n";
    }

    return kOk;
}

int AssignCommand::answer(const std::string& id, bool approve) const
{
    std::string why;
    if (!call("POST", kRequests + "/" + id, Json().set("approve", approve), &why))
    {
        return fail(why);
    }

    std::cout << (approve ? "approved, to be installed\n" : "denied\n");
    return kOk;
}
