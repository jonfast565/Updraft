#include "AssignCommand.h"

#include "Fleet.h"
#include "FleetProfile.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/AuditRecord.h"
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

constexpr int kOk = 0, kFail = 1, kUsage = 2;
const std::string kAssignments = "/admin/assignments", kRequests = "/admin/software-requests";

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

struct Chooser
{
    const char *option, *key;
};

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

CommandLine options()
{
    CommandLine p("updraftctl fleet", "Software for machines, and requests for it");
    p.add({ "server", "url", "Fleet server base URL", "" })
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
        p.add({ c.option, "id", std::string("add: the machines of this ") + c.option + " (repeatable)", "", {}, true });
        p.add({ std::string("except-") + c.option, "id", "add: but not these (repeatable)", "", {}, true });
    }

    p.positionals(1, 500, "assign|requests [show|add|confirm|retry|end|approve|deny ...]");
    return p;
}

std::string machines(std::int64_t n)
{
    return n == 1 ? "1 machine" : std::to_string(n) + " machines";
}

std::string joined(const Json& list)
{
    std::vector<std::string> all;

    for (const Json& one : list.array())
    {
        all.push_back(one.asString());
    }

    return Text::join(all, ", ");
}

bool number(const std::string& s)
{
    std::int64_t n = 0;
    return Text::toInt64(s, &n) && n > 0;
}

} // namespace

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

int AssignCommand::run(const std::vector<std::string>& args)
{
    CommandLine p = options();
    std::string why;

    if (!p.parse(args, &why))
    {
        return bad(why);
    }

    if (p.helpRequested())
    {
        std::cout << kText << "\n" << p.helpText();
        return kOk;
    }

    FleetProfile::fill(&p);

    if (!p.isSet("server"))
    {
        return bad("--server is needed");
    }

    if (!FleetCommand::completeIds(&p, { "machine", "except-machine" }, &why))
    {
        return fail(why);
    }

    const AssignCommand c(p);
    const auto& a = c.m_args;

    if (p.positional()[0] == "requests")
    {
        if (a.empty())
        {
            return c.requests();
        }

        const bool good = a.size() == 2 && (a[0] == "approve" || a[0] == "deny") && number(a[1]);
        return good ? c.answer(a[1], a[0] == "approve") : bad("say approve or deny, and the number of the request");
    }

    if (a.empty())
    {
        return c.list();
    }

    if (a[0] == "add")
    {
        return c.add({ a.begin() + 1, a.end() });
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

    const auto it = kVerbs.find(a[0]);

    if (it == kVerbs.end())
    {
        return bad("unknown: assign " + a[0]);
    }

    return a.size() == 2 && number(a[1]) ? (c.*it->second)(a[1]) : bad(a[0] + " needs the number of an assignment");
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

// ---- assignments ----------------------------------------------------------------------------------------------------------------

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
    const std::string packages = joined(a["packages"]), collection = a["collection"].asString();
    return (collection.empty() ? packages : "collection " + collection + " (" + packages + ")") + "   for " +
           who(a["target"]) + "   " +
           (a["required"].asBool()   ? "required"
            : a["standing"].asBool() ? "standing"
                                     : "once");
}

int AssignCommand::list() const
{
    std::string why;
    const auto r = call("GET", kAssignments, {}, &why);

    if (!r)
    {
        return fail(why);
    }

    if ((*r)["assignments"].size() == 0)
    {
        std::cout << "nothing is assigned\n";
    }

    for (const Json& a : (*r)["assignments"].array())
    {
        std::cout << a["id"].asInt() << "   " << what(a) << "\n    " << machines(a["machines"].asInt()) << ": "
                  << a["has"].asInt() << " have it, " << a["missing"].asInt() << " not yet, " << a["unknown"].asInt()
                  << " don't tell\n";

        if (const auto n = a["asks"].asInt(); n > 0)
        {
            std::cout << "    " << n << " more would get it: updraftctl fleet assign confirm " << a["id"].asInt()
                      << "\n";
        }
    }

    return kOk;
}

int AssignCommand::show(const std::string& id) const
{
    std::string why;
    const auto a = call("GET", kAssignments + "/" + id, {}, &why);

    if (!a)
    {
        return fail(why);
    }

    std::cout << what(*a) << "\n";
    bool untold = false;

    for (const Json& r : (*a)["rows"].array())
    {
        const std::string &state = r["state"].asString(), &reason = r["why"].asString();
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
        Json o = Json::Object{};

        for (const Chooser& c : kChoosers)
        {
            if (const auto v = m_p.values(prefix + c.option); !v.empty())
            {
                o.set(c.key, Json(Json::Array(v.begin(), v.end())));
            }
        }

        return o;
    };

    Json t = lists("");

    if (m_p.isSet("all"))
    {
        t.set("all", true);
    }

    if (t.size() == 0)
    {
        return {};
    }

    if (Json except = lists("except-"); except.size() > 0)
    {
        t.set("except", std::move(except));
    }

    return t;
}

int AssignCommand::add(const std::vector<std::string>& packages) const
{
    const Json t = target();

    if (packages.empty() != m_p.isSet("collection"))
    {
        return bad("name packages, or one --collection");
    }

    if (t.isNull())
    {
        return bad("say which machines: --all, --group, --tag, --smart-group or --machine");
    }

    if (m_p.isSet("required") && !m_p.isSet("standing"))
    {
        return bad("--required needs --standing");
    }

    std::string why;
    const auto seen = call("POST", kAssignments + "/preview", Json().set("target", t), &why);

    if (!seen)
    {
        return fail(why);
    }

    const auto n = std::int64_t((*seen)["machines"].size()), unsure = (*seen)["undetermined"].asInt();
    std::cout << (m_p.isSet("collection") ? "Collection " + m_p.value("collection") : Text::join(packages, ", "))
              << " for " << who(t) << "\n";

    if (!agreed("It reaches " + machines(n) + (unsure > 0 ? ", and can't tell for " + std::to_string(unsure) : "") +
                "."))
    {
        return fail("nothing was assigned");
    }

    Json body = Json()
                    .set("target", t)
                    .set("standing", m_p.isSet("standing"))
                    .set("required", m_p.isSet("required"))
                    .set("reach", n);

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
    const auto a = call("GET", kAssignments + "/" + id, {}, &why);

    if (!a)
    {
        return fail(why);
    }

    const std::int64_t n = (*a)["asks"].asInt();

    if (n == 0)
    {
        std::cout << "nothing waits\n";
        return kOk;
    }

    std::cout << what(*a) << "\n";

    if (!agreed("It would reach " + machines(n) + " more."))
    {
        return fail("not confirmed");
    }

    const auto r = call("POST", kAssignments + "/" + id + "/confirm", Json().set("reach", n), &why);

    if (!r)
    {
        return fail(why);
    }

    std::cout << "confirmed for " << machines((*r)["machines"].asInt()) << "\n";
    return kOk;
}

int AssignCommand::retry(const std::string& id) const
{
    std::string why;
    const auto r = call("POST", kAssignments + "/" + id + "/retry", Json(Json::Object{}), &why);

    if (!r)
    {
        return fail(why);
    }

    std::cout << "tries again on " << machines((*r)["machines"].asInt()) << "\n";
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

// ---- requests -------------------------------------------------------------------------------------------------------------------

int AssignCommand::requests() const
{
    std::string why;
    const std::string server = m_p.value("server");
    const auto r = FleetCommand::callRaw(server, FleetCommand::tokenFor(server, m_p.value("token-file")), "GET",
                                         kRequests, {}, &why); // the notes have line breaks

    if (!r)
    {
        return fail(why);
    }

    if ((*r)["requests"].size() == 0)
    {
        std::cout << "nobody asked for anything\n";
    }

    for (const Json& q : (*r)["requests"].array())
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
