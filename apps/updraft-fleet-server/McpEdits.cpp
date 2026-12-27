#include "McpEdits.h"

#include "updraft/base/Crypto.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/RuleSchema.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/SettingsSchema.h"

#include <algorithm>
#include <map>
#include <set>

using updraft::SettingsSchema;
using updraft::base::Crypto;
using updraft::base::Json;
using updraft::fleet::RuleLanguage;
using updraft::fleet::RuleParser;

namespace
{

constexpr const char* kLanguage =
    "A rule: rule <id> \"<title>\" for group \"<host group>\": <condition>\n"
    "The title and `for group` can be left out. The id is 1-40 of a-z 0-9 . _ -\n"
    "A condition: <object>.<field> <operator> <value>, joined with and, or, not and parentheses.\n"
    "Operators: == != < <= > >= contains startswith, and after a field: exists, missing. The field's type decides which are allowed.\n"
    "Text is in double quotes, sizes and durations have a unit (10 GB, 30 d), versions are written bare (1.2.0).\n"
    "Say what should be true. A fact that a machine has not reported is Unknown, never a pass.\n"
    "Example: rule disk-space \"10 GB free\": disk.free >= 10 GB\n\n";

}

const McpEdits::Kind McpEdits::kRules{ "/admin/rules", "rules" },
    McpEdits::kCategories{ "/admin/machine-categories", "categories" },
    McpEdits::kGroups{ "/admin/smart-groups", "groups" };

// Rules have no revision of their own at the server.
std::string McpEdits::revisionOf(const Kind& k, const Json& read)
{
    return read.contains("revision") ? read["revision"].asString()
                                     : Crypto::sha256Hex(read[k.member].dump()).substr(0, 16);
}

McpEdits::Outcome McpEdits::change(const Kind& k, const Json& a, const Work& w, const Edit& edit)
{
    const auto now = w.look(McpTools::plain("GET", k.path));

    if (now.status != 200)
    {
        return now.outcome();
    }

    const std::string revision = revisionOf(k, now.body);

    if (a["revision"].asString() != revision)
    {
        return Outcome::failed("Someone else changed them. List them again before you change one.");
    }

    Json::Array list = now.body[k.member].array();

    if (const std::string why = edit(&list); !why.empty())
    {
        return Outcome::failed(why);
    }

    Json sent = Json().set(k.member, std::move(list));

    if (now.body.contains("revision"))
    {
        sent.set("revision", revision);
    }

    const auto done = w.ask(McpTools::plain("PUT", k.path, sent));
    if (done.status != 200)
    {
        return done.outcome();
    }

    return { Json().set("revision", revisionOf(k, w.look(McpTools::plain("GET", k.path)).body)), {} };
}

McpEdits::Outcome McpEdits::put(const Kind& k, const Json& a, const Work& w, const Json& entry)
{
    return change(k, a, w,
                  [&](Json::Array* list)
                  {
                      const auto it = std::find_if(list->begin(), list->end(),
                                                   [&](const Json& o)
                                                   {
                                                       return o["id"] == entry["id"];
                                                   });
                      it == list->end() ? list->push_back(entry) : void(*it = entry);
                      return std::string();
                  });
}

McpEdits::Outcome McpEdits::remove(const Kind& k, const Json& a, const Work& w)
{
    return change(k, a, w,
                  [&](Json::Array* list)
                  {
                      return std::erase_if(*list,
                                           [&](const Json& o)
                                           {
                                               return o["id"] == a["id"];
                                           })
                                 ? std::string()
                                 : std::string("There is none with that id.");
                  });
}

// ---- rules ----------------------------------------------------------------------------------------------------------------------

// The revision is that of the whole rules, also for a key that isn't shown the scripts in them.
McpEdits::Outcome McpEdits::listRules(const Json&, const Work& w)
{
    const auto all = w.look(McpTools::plain("GET", kRules.path)), shown = w.ask(McpTools::plain("GET", kRules.path));
    Outcome o = shown.outcome();

    if (o.failure.empty())
    {
        o.value.set("revision", revisionOf(kRules, all.body));
    }

    return o;
}

McpEdits::Outcome McpEdits::setRule(const Json& a, const Work& w)
{
    const auto parsed = RuleLanguage::parse(a["text"].asString());

    if (!parsed.ok())
    {
        return Outcome::failed("line " + std::to_string(parsed.errors[0].line) + ", column " +
                               std::to_string(parsed.errors[0].column) + ": " + parsed.errors[0].message);
    }

    if (parsed.rules.size() != 1)
    {
        return Outcome::failed("Give exactly one rule.");
    }

    Json rule = RuleParser::toJson(parsed.rules[0]);
    return change(kRules, a, w,
                  [&](Json::Array* list)
                  {
                      const auto it = std::find_if(list->begin(), list->end(),
                                                   [&](const Json& o)
                                                   {
                                                       return o["id"] == rule["id"];
                                                   });

                      for (const char* part : { "fix", "notice" })
                      {
                          const Json& value =
                              a.contains(part) || it == list->end() ? a[part] : (*it)[part]; // what isn't named stays
                          if (!value.isNull())
                          {
                              rule.set(part, value);
                          }
                      }

                      std::string why;
                      if (!RuleParser::fromJson(rule, &why))
                      {
                          return why;
                      }

                      it == list->end() ? list->push_back(rule) : void(*it = rule);
                      return std::string();
                  });
}

McpEdits::Outcome McpEdits::removeRule(const Json& a, const Work& w)
{
    return remove(kRules, a, w);
}

McpEdits::Outcome McpEdits::ruleLanguage(const Json&, const Work&)
{
    return { Json().set("text", kLanguage + updraft::fleet::RuleSchema::markdown()), {} };
}

// ---- sorting --------------------------------------------------------------------------------------------------------------------

McpEdits::Outcome McpEdits::setCategory(const Json& a, const Work& w)
{
    return put(kCategories, a, w, Json().set("id", a["id"]).set("name", a["name"]).set("values", a["values"]));
}

McpEdits::Outcome McpEdits::removeCategory(const Json& a, const Work& w)
{
    return remove(kCategories, a, w);
}

McpEdits::Outcome McpEdits::setSmartGroup(const Json& a, const Work& w)
{
    return put(kGroups, a, w, Json().set("id", a["id"]).set("name", a["name"]).set("where", a["where"]));
}

McpEdits::Outcome McpEdits::removeSmartGroup(const Json& a, const Work& w)
{
    return remove(kGroups, a, w);
}

// ---- alerts ---------------------------------------------------------------------------------------------------------------------

// Who is told stays as it is: a changed receiver would send what the server knows somewhere else.
McpEdits::Outcome McpEdits::setAlertLimits(const Json& a, const Work& w)
{
    if (a.size() == 0)
    {
        return Outcome::failed("Say what to change.");
    }

    const char* const path = "/admin/alerts/settings";
    const auto now = w.look(McpTools::plain("GET", path));

    if (now.status != 200)
    {
        return now.outcome();
    }

    Json next = now.body["settings"];

    for (const auto& [name, value] : a.object())
    {
        next.set(name, value);
    }

    const auto done = w.ask(McpTools::plain("PUT", path, next));

    if (done.status != 200)
    {
        return done.outcome();
    }

    Json limits =
        Json::Object{}; // the server answers with the receivers too, which this key may not be allowed to read

    for (const char* part : { "contact", "rules", "help", "rights", "trust", "quiet" })
    {
        limits.set(part, done.body["settings"][part]);
    }

    return { Json().set("settings", std::move(limits)), {} };
}

// ---- drafts of commands -----------------------------------------------------------------------------------------------------------

// The arguments of a tool are flat; a command has them in an object of their own for some actions.
Json McpEdits::proposal(const std::string& action, const Json& a)
{
    static const std::map<std::string, std::string> inner
    {
        {
            "run-script",
            "script"
        },
        {
            "packages",
            "packages"
        },
        {
            "message",
            "message"
        },
        {
            "fetch",
            "fetch"
        }
    };

    static const std::set<std::string> outer
    {
        "machines", "host_groups", "all", "product", "version", "override_window", "accept_license", "schedule"
    },
        beside{ "reason", "valid_minutes", "what", "names", "snapshot" };
    const std::string kind = action.empty() ? a["what"].asString() : action;
    Json command = Json().set("action", kind), part = Json::Object{};

    for (const auto& [name, value] : a.object())
    {
        if (outer.contains(name))
        {
            command.set(name, value);
        }
        else if (!beside.contains(name))
        {
            part.set(name, value);
        }
    }

    if (kind == "vm")
    {
        Json vms = Json::Array{};

        for (const Json& name : a["names"].array())
        {
            Json one = Json().set("op", a["op"]).set("name", name);
            vms.push(a.contains("snapshot") ? one.set("snapshot", a["snapshot"]) : one);
        }

        command.set("vms", std::move(vms));
    }
    else if (const auto it = inner.find(kind); it != inner.end())
    {
        if (kind == "packages" && !part.contains("packages"))
        {
            part.set("packages", Json::Array{});
        }

        command.set(it->second, std::move(part));
    }

    Json sent = Json().set("command", std::move(command)).set("reason", a["reason"]);
    return a.contains("valid_minutes") ? sent.set("valid_minutes", a["valid_minutes"]) : sent;
}

McpEdits::Outcome McpEdits::draft(const std::string& action, const Json& a, const Work& w)
{
    const Json sent = proposal(action, a);
    const auto done = w.ask(McpTools::plain("POST", "/admin/drafts", sent));

    if (done.status != 200)
    {
        return done.outcome();
    }

    return
    {
        Json()
            .set("id", done.body["id"])
            .set("state", "waiting")
            .set(
                "note",
                "Nothing runs yet: a person looks at it in the console and approves it, or denies it. get_draft says what became of it."),
        {}
    };
}

// ---- commands that automation signs ----------------------------------------------------------------------------------------------

McpEdits::Outcome McpEdits::send(const Json& sent, const Work& w)
{
    const auto done = w.ask(McpTools::plain("POST", "/admin/automation/run", sent));

    if (done.status != 200)
    {
        return done.outcome();
    }

    return
    {
        Json()
            .set("id", done.body["id"])
            .set(
                "note",
                "It is approved and on its way. Ask get_command_results until every machine has a final outcome; what a script wrote is in get_automatic_output. automation-off means that a machine's owner takes no such commands: draft it instead."),
        {}
    };
}

McpEdits::Outcome McpEdits::runNow(const std::string& action, const Json& a, const Work& w)
{
    return send(proposal(action, a), w);
}

McpEdits::Outcome McpEdits::control(const Json& a, const Work& w)
{
    return send(Json()
                    .set("command",
                         Json().set("action", "job").set("job", Json().set("op", a["op"]).set("command", a["command"])))
                    .set("reason", a["reason"]),
                w);
}

// ---- what the server signs ------------------------------------------------------------------------------------------------------

McpEdits::Outcome McpEdits::published(const char* file, const char* member, const Work& w)
{
    const auto text = w.published(file);

    if (!text)
    {
        return { Json().set(member, Json()).set("base", ""), {} };
    }

    const auto parsed = Json::parse(*text);

    if (!parsed)
    {
        return Outcome::failed(std::string("The server's ") + file + " can't be read.");
    }

    return { Json().set(member, *parsed).set("base", Crypto::sha256Hex(*text)), {} };
}

McpEdits::Outcome McpEdits::policy(const Json&, const Work& w)
{
    return published("channels.json", "policy", w);
}

McpEdits::Outcome McpEdits::catalog(const Json&, const Work& w)
{
    return published(updraft::Catalog::kName, "catalog", w);
}

McpEdits::Outcome McpEdits::changePolicy(const Json& a, const Work& w)
{
    return sign("/admin/policy", a, w);
}

McpEdits::Outcome McpEdits::changeCatalog(const Json& a, const Work& w)
{
    const auto& all = a["changes"].array();
    const bool grants = std::any_of(all.begin(), all.end(),
                                    [](const Json& c)
                                    {
                                        return c["do"].asString() == "grant";
                                    });
    return grants ? Outcome::failed("A person approves a grant, in the console.") : sign("/admin/catalog", a, w);
}

// The answer has the whole new file, for consoles; here its hash is enough to go on.
McpEdits::Outcome McpEdits::sign(const char* path, const Json& a, const Work& w)
{
    const auto done = w.ask(McpTools::plain("POST", path, a));

    if (done.status != 200)
    {
        return done.outcome();
    }

    return
    {
        Json()
            .set("serial", done.body["serial"])
            .set("warnings", done.body["warnings"])
            .set("base", Crypto::sha256Hex(done.body["file"].asString())),
        {}
    };
}

// The answer has all the settings of that layer, which this key may not be allowed to read.
McpEdits::Outcome McpEdits::changeSettings(const Json& a, const Work& w)
{
    const auto done = w.ask(McpTools::plain("PUT", "/admin/machine-settings", a));

    if (done.status != 200)
    {
        return done.outcome();
    }

    return { Json().set("changed", a["set"]).set("waiting", done.body["waiting"]), {} };
}

McpEdits::Outcome McpEdits::settingsReference(const Json&, const Work&)
{
    static const char* const kTypes[] = { "flag", "number", "choice", "text", "texts", "object" };
    Json list = Json::Array{};

    for (const auto& e : SettingsSchema::entries())
    {
        if (e.part == SettingsSchema::Part::Software)
        {
            continue;
        }

        Json o = Json()
                     .set("setting", e.path)
                     .set("type", kTypes[int(e.type)])
                     .set("signed_by", e.part == SettingsSchema::Part::Protected ? "a person" : "the server");

        if (e.most != 0)
        {
            o.set("least", e.least).set("most", e.most);
        }

        Json choices = Json::Array{};

        for (const std::string& c : e.choices)
        {
            choices.push(c);
        }

        if (choices.size() > 0)
        {
            o.set("choices", std::move(choices));
        }

        list.push(std::move(o));
    }

    return { Json().set("settings", std::move(list)), {} };
}
