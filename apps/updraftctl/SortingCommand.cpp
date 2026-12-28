#include "SortingCommand.h"

#include "FleetCommand.h"
#include "FleetProfile.h"

#include "updraft/fleet/MachineCategories.h"
#include "updraft/fleet/MachineTags.h"
#include "updraft/fleet/SmartGroups.h"

#include <iostream>

using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::fleet::MachineCategories;
using updraft::fleet::MachineTags;
using updraft::fleet::SmartGroups;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;
const std::string kCategories = "/admin/machine-categories";
const std::string kGroups = "/admin/smart-groups";

const char* const kText =
    "usage: updraftctl fleet category                                  what the machines are sorted by, and how many have each value\n"
    "       updraftctl fleet category save role|role.kiosk --name NAME  a category or one of its values, new or with another name\n"
    "       updraftctl fleet category remove role|role.kiosk            once no machine has it\n"
    "       updraftctl fleet category set role.kiosk (--machine ID ... | --tag TAG ... | --where CONDITION)     one value of each category for a machine\n"
    "       updraftctl fleet category unset role (--machine ID ... | --tag TAG ... | --where CONDITION)\n"
    "       updraftctl fleet smart-group                               the conditions that have a name\n"
    "       updraftctl fleet smart-group save ID --name NAME --where CONDITION | remove ID\n"
    "       each with --server URL and your sign-in (fleet login); changing categories needs an admin\n";

} // namespace

CommandLine SortingCommand::options()
{
    CommandLine line("updraftctl fleet", "Categories of machines, and smart groups");

    line.add({ "server", "url", "Fleet server base URL", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
        .add({ "name", "text", "save: what people read", "" })
        .add({ "machine", "id", "category set, unset: this machine (repeatable)", "", {}, true })
        .add({ "tag", "tag", "category set, unset: the machines that have this tag (repeatable)", "", {}, true })
        .add({ "where", "condition", "The machines this condition holds for; smart-group save: its condition", "" })
        .positionals(1, 3, "category|smart-group [save|remove|set|unset ID]");
    return line;
}

// The object of `list` with this id, added when it is missing.
Json SortingCommand::named(const Json& list, const std::string& id, const std::function<void(Json*)>& change)
{
    Json out = Json::Array{};
    bool found = false;

    for (const Json& one : list.array())
    {
        Json next = one;

        if (one["id"].asString() == id)
        {
            change(&next);
            found = true;
        }

        out.push(std::move(next));
    }

    if (found)
    {
        return out;
    }

    Json fresh = Json().set("id", id);

    change(&fresh);
    return out.push(std::move(fresh)), out;
}

Json SortingCommand::without(const Json& list, const std::string& id)
{
    Json out = Json::Array{};

    for (const Json& one : list.array())
    {
        if (one["id"].asString() != id)
        {
            out.push(one);
        }
    }

    return out;
}

bool SortingCommand::has(const Json& list, const std::string& id)
{
    return without(list, id).size() != list.size();
}

bool SortingCommand::owns(const std::string& verb)
{
    return verb == "category" || verb == "smart-group";
}

int SortingCommand::bad(const std::string& why)
{
    std::cerr << "error: " << why << "\n" << kText;
    return kUsage;
}

int SortingCommand::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kFail;
}

int SortingCommand::run(const std::vector<std::string>& args)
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

    if (!FleetCommand::completeIds(&line, { "machine" }, &why))
    {
        return fail(why);
    }

    const SortingCommand command(line);

    return line.positional()[0] == "category" ? command.category() : command.smartGroup();
}

std::optional<Json> SortingCommand::call(const std::string& method, const std::string& path, const Json& body,
                                         std::string* why) const
{
    const std::string server = m_p.value("server");

    return FleetCommand::call(server, FleetCommand::tokenFor(server, m_p.value("token-file")), method, path,
                              body.isNull() ? std::string() : body.dump(), why);
}

int SortingCommand::edit(const std::string& path, const char* name, const std::function<std::string(Json*)>& edit) const
{
    std::string why;
    const auto now = call("GET", path, {}, &why);

    if (!now)
    {
        return fail(why);
    }

    Json list = (*now)[name];

    if (why = edit(&list); !why.empty())
    {
        return fail(why);
    }

    if (!call("PUT", path, Json().set(name, std::move(list)).set("revision", (*now)["revision"]), &why))
    {
        return fail(why);
    }

    std::cout << "saved\n";
    return kOk;
}

int SortingCommand::category() const
{
    if (m_args.empty())
    {
        return showCategories();
    }

    if (m_args.size() != 2)
    {
        return bad("name a category, or one of its values as CATEGORY.VALUE");
    }

    const std::string& what = m_args[0];
    const auto dot = m_args[1].find('.');
    const std::string id = m_args[1].substr(0, dot);
    const std::string value = dot == std::string::npos ? std::string() : m_args[1].substr(dot + 1);

    if (dot != std::string::npos && value.empty())
    {
        return bad("\"" + m_args[1] + "\" names no value");
    }

    if (what == "save")
    {
        return saveCategory(id, value);
    }

    if (what == "remove")
    {
        return removeCategory(id, value);
    }

    if (what == "set")
    {
        return value.empty() ? bad("set needs CATEGORY.VALUE") : setValue(id, value);
    }

    if (what == "unset")
    {
        return !value.empty() ? bad("unset takes the category alone: a machine has one value of it")
                              : setValue(id, value);
    }

    return bad("unknown: category " + what);
}

int SortingCommand::showCategories() const
{
    std::string why;
    const auto answer = call("GET", kCategories, {}, &why);

    if (!answer)
    {
        return fail(why);
    }

    for (const Json& c : (*answer)["categories"].array())
    {
        std::cout << c["id"].asString() << "   " << c["name"].asString()
                  << (c["values"].size() == 0 ? "   (no values yet)\n" : "\n");

        for (const Json& v : c["values"].array())
        {
            const std::string tag = c["id"].asString() + "." + v["id"].asString();

            std::cout << "  " << tag << "   " << v["name"].asString() << "   " << (*answer)["machines"][tag].asInt()
                      << "\n";
        }
    }

    for (const auto& [tag, n] : (*answer)["loose"].object())
    {
        std::cout << "only a tag, on " << n.asInt() << ": " << tag << "   (updraftctl fleet category save " << tag
                  << " makes it a value)\n";
    }

    return kOk;
}

int SortingCommand::saveCategory(const std::string& id, const std::string& value) const
{
    if (!m_p.isSet("name"))
    {
        return bad("save needs --name");
    }

    const Json name = m_p.value("name");

    const auto changeCategory = [&](Json* list) -> std::string
    {
        if (!value.empty() && !has(*list, id))
        {
            return "there is no category \"" + id + "\"";
        }

        const auto change = [&](Json* c)
        {
            if (value.empty())
            {
                c->set("name", name).set("values", (*c)["values"].isArray() ? (*c)["values"] : Json(Json::Array{}));
            }
            else
            {
                const auto setName = [&](Json* v)
                {
                    v->set("name", name);
                };

                c->set("values", named((*c)["values"], value, setName));
            }
        };

        *list = named(*list, id, change);

        return {};
    };

    return edit(kCategories, "categories", changeCategory);
}

int SortingCommand::removeCategory(const std::string& id, const std::string& value) const
{
    const auto changeValue = [&](Json* list) -> std::string
    {
        bool found = has(*list, id);

        if (found && value.empty())
        {
            *list = without(*list, id);
        }
        else if (found)
        {
            const auto change = [&](Json* c)
            {
                found = has((*c)["values"], value);
                c->set("values", without((*c)["values"], value));
            };

            *list = named(*list, id, change);
        }

        return found ? "" : "there is no \"" + m_args[1] + "\"";
    };

    return edit(kCategories, "categories", changeValue);
}

int SortingCommand::setValue(const std::string& id, const std::string& value) const
{
    if (int(m_p.isSet("machine")) + int(m_p.isSet("where")) + int(m_p.isSet("tag")) != 1)
    {
        return bad("choose the machines with one of --machine, --where, --tag");
    }

    std::string why;
    std::vector<std::string> ids = m_p.values("machine");

    if (ids.empty())
    {
        const std::string server = m_p.value("server");
        const auto found = FleetCommand::find(
            server, FleetCommand::tokenFor(server, m_p.value("token-file")),
            m_p.isSet("where") ? m_p.value("where") : MachineTags::condition(m_p.values("tag")), &why);

        if (!found)
        {
            return fail(why);
        }

        for (const Json& m : (*found)["machines"].array())
        {
            ids.push_back(m["id"].asString());
        }

        if (ids.empty())
        {
            return fail("no machine matches");
        }
    }

    const Json body = Json()
                          .set("machines", Json(Json::Array(ids.begin(), ids.end())))
                          .set("set", Json().set(id, value.empty() ? Json() : Json(value)));
    if (!call("POST", kCategories + "/values", body, &why))
    {
        return fail(why);
    }

    std::cout << (value.empty() ? id + " is not set on " : id + "." + value + " is set on ") << ids.size()
              << (ids.size() == 1 ? " machine\n" : " machines\n");
    return kOk;
}

int SortingCommand::smartGroup() const
{
    if (m_args.empty())
    {
        return showGroups();
    }

    if (m_args.size() != 2)
    {
        return bad("name a smart group");
    }

    if (m_args[0] == "save")
    {
        return saveGroup(m_args[1]);
    }

    if (m_args[0] == "remove")
    {
        return removeGroup(m_args[1]);
    }

    return bad("unknown: smart-group " + m_args[0]);
}

int SortingCommand::showGroups() const
{
    std::string why;
    const auto answer = call("GET", kGroups, {}, &why);

    if (!answer)
    {
        return fail(why);
    }

    if ((*answer)["groups"].size() == 0)
    {
        std::cout << "no smart groups\n";
    }

    for (const Json& g : (*answer)["groups"].array())
    {
        std::cout << g["id"].asString() << "   " << g["name"].asString() << "   " << g["where"].asString() << "\n";
    }

    return kOk;
}

int SortingCommand::saveGroup(const std::string& id) const
{
    if (!m_p.isSet("name") && !m_p.isSet("where"))
    {
        return bad("save needs --name and --where");
    }

    if (const std::string wrong = m_p.isSet("where") ? SmartGroups::whereProblem(m_p.value("where")) : std::string();
        !wrong.empty())
    {
        return bad(wrong);
    }

    const auto changeGroup = [&](Json* list) -> std::string
    {
        if (!has(*list, id) && !(m_p.isSet("name") && m_p.isSet("where")))
        {
            return "a new smart group needs --name and --where";
        }

        const auto change = [&](Json* g)
        {
            for (const char* f : { "name", "where" })
            {
                if (m_p.isSet(f))
                {
                    g->set(f, m_p.value(f));
                }
            }
        };

        *list = named(*list, id, change);

        return {};
    };

    return edit(kGroups, "groups", changeGroup);
}

int SortingCommand::removeGroup(const std::string& id) const
{
    const auto removeGroup = [&](Json* list) -> std::string
    {
        if (!has(*list, id))
        {
            return "there is no smart group \"" + id + "\"";
        }

        *list = without(*list, id);

        return {};
    };

    return edit(kGroups, "groups", removeGroup);
}
