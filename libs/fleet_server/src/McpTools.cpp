#include "McpTools.h"

#include "Fetch.h"
#include "Install.h"
#include "McpEdits.h"
#include "McpToolsScript.h"
#include "Message.h"
#include "Packages.h"
#include "Plain.h"
#include "Rollback.h"
#include "ToolEffect.h"
#include "Uninstall.h"
#include "updraft/accounts/EndpointTable.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/Fetch.h"
#include "updraft/fleet/Script.h"
#include "updraft/rule_lang/Packages.h"
#include "Vm.h"

#include <algorithm>
#include <iterator>

using updraft::base::Text;
using updraft::base::Url;
using updraft::mcp::Tool;

namespace
{

using S = updraft::mcp::Schema;
using Entry = McpTools::Entry;
using Param = McpTools::Param;
using Place = McpTools::Place;

Param path(const char* name, const char* about)
{
    return { name, Place::Path, S::text(about, 200).needed() };
}

Param body(const char* name, S schema)
{
    return { name, Place::Body, std::move(schema) };
}

}

Param McpTools::query(const char* name, S schema, const char* as)
{
    return { name, Place::Query, std::move(schema), as };
}

Param McpTools::machine()
{
    return path("machine", "The machine's id (from list_machines).");
}

Param McpTools::command()
{
    return path("command", "The command's id (from list_commands).");
}

Param McpTools::after()
{
    return query("after",
                 S::whole("Only what comes after this number: `next` of the last answer.", 0, INT64_C(1) << 53));
}

Param McpTools::revision(const char* from)
{
    return body(
        "revision",
        S::text(std::string("The `revision` that ") + from + " told: a change to an older state is refused.", 64)
            .needed());
}

S McpTools::names(const char* about, std::size_t most)
{
    return S::list(about, S::text("", 200), most);
}

S McpTools::target()
{
    const auto part = [](const char* about)
    {
        return S::object(about,
        {
            { "groups", names("Host groups", 200) },
            { "tags", names("Tags; a value of a category is the tag category.value", 200) },
            { "smart", names("Ids of smart groups", 200) },
            { "machines", names("Machine ids") }
        });
    };

    S currentPart =
        part("Which machines: {\"all\": true}, or those in any of these lists, and never those in `except`.");

    currentPart.add("all", S::flag("All machines")).add("except", part("Never these"));
    return currentPart.needed();
}

S McpTools::packageNames()
{
    return S::list("Which ones, where `op` takes names",
                   S::object("", { { "name", S::text("", 200).needed() }, { "version", S::text("", 100) } }), 64);
}

std::vector<Param> McpTools::with(std::vector<Param> a, std::vector<Param> more)
{
    a.insert(a.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
    return a;
}

std::vector<Param> McpTools::scriptParams()
{
    return
    {
        body("interpreter", S::choice("Its language", updraft::fleet::Script::interpreters()).needed()),
        body("body", S::text("The script itself", updraft::fleet::Script::kMaxBody).needed()),
        body("args", S::list("Arguments", S::text("", 1000), 32)),
        body("timeout_sec", S::whole("It is stopped after so many seconds (1800 when not said).", 1, 14400)),
        body("checks",
             S::list("What has to hold afterwards",
                     S::object(
                         "",
                         {
                             { "name", S::text("", 40).needed() },
                             {
                                 "kind",
                                 S::choice("", { "exit-code", "output-contains", "file-exists", "program" }).needed()
                             },
                             { "value", S::text("The code, the text or the path", 500).needed() }
                         }),
                     16))
    };
}

// Whom a draft is for, and why: the same for every kind.
std::vector<Param> McpTools::draft(std::vector<Param> own)
{
    own.push_back(body("reason", S::text("Why: the person who decides reads this first", 1000).needed()));
    own.push_back(body("machines", names("Machine ids (from list_machines). This, `host_groups` or `all`", 100)));
    own.push_back(body("host_groups", names("Host groups", 50)));
    own.push_back(body("all", S::flag("Every machine")));
    own.push_back(
        body("valid_minutes",
             S::whole("How long machines may still take it, once it is sent (a day when not said).", 1, 43200)));
    return own;
}

// The same for what runs at once.
std::vector<Param> McpTools::now(std::vector<Param> own)
{
    own.push_back(body("reason", S::text("Why: people read it in the server's record", 1000).needed()));
    own.push_back(body("machines", names("Machine ids: only those get_automation lists", 20).needed()));
    own.push_back(body("valid_minutes", S::whole("How long machines may still take it (15 when not said).", 1, 240)));
    return own;
}

Entry McpTools::entry(ToolEffect kind, const char* name, const char* title, const char* about, std::string_view method,
                      std::string_view pattern, std::vector<Param> params, const char* list, McpTools::Run run)
{
    Entry entry
    {
        Tool
        {
            name,
            title,
            about
        },
        method,
        pattern,
        std::move(params),
        list,
        run
    };

    entry.tool.reads = kind == ToolEffect::Reads;
    entry.tool.destroys = kind == ToolEffect::Destroys;
    entry.tool.repeatable = kind == ToolEffect::Again;

    for (const Param& p : entry.params)
    {
        entry.tool.takes.add(p.name, p.schema);
    }

    if (entry.list.empty())
    {
        return entry;
    }

    entry.tool.takes.add("limit", S::whole("How many entries at most (50 when not said).", 1, McpTools::kLongestPage));
    entry.tool.takes.add("offset", S::whole("Skip so many: `next_offset` of the last answer.", 0, 1'000'000));
    entry.tool.takes.add("fields",
                         S::list("Only these members of each entry, to keep the answer short.", S::text("", 60), 60));
    return entry;
}

McpTools::Outcome McpTools::Reply::outcome() const
{
    if (status == 200)
    {
        Outcome outcome
        {
            body,
            {}
        };

        outcome.value.erase("ok");
        return outcome;
    }

    const std::string& said = body["message"].asString();

    return Outcome::failed(said.empty() ? "The server refused this (" + std::to_string(status) + ")." : said);
}

std::vector<McpTools::Entry> McpTools::made()
{
    using K = ToolEffect;
    using E = McpEdits;
    std::vector<Entry> entries;

    entries.push_back(entry(
        K::Reads, "list_machines", "Machines",
        "The machines of the fleet: name, system, presence, products, tags, problems. With `where`, those a condition in the rule language holds for (get_rule_language).",
        "GET", "/admin/machines",
        {
            query("where",
                  S::text("A condition, such as: disk.free < 10 GB and machine.platform startswith \"windows\"", 2000)),
            query("facts", S::flag("Also every reported fact. Large: use `fields` or a small `limit`."))
        },
        "machines"));
    entries.push_back(
        entry(K::Reads, "get_machine", "One machine",
              "Everything one machine reports: facts, software, findings against the rules, tags and notes.", "GET",
              "/admin/machines/*", { machine() }));
    entries.push_back(
        entry(K::Reads, "get_machine_history", "A machine's history", "How one measured value of a machine developed.",
              "GET", "/admin/machines/*",
              { machine(), query("metric", S::text("A numeric fact, such as disk.free_gb", 100).needed(), "history") },
              "points"));
    entries.push_back(entry(K::Reads, "list_machine_changes", "What changed on machines",
                            "Changes the machines reported: software, hardware, accounts, settings. The newest first.",
                            "GET", "/admin/changes",
                            {
                                query("machine", S::text("Only this machine's (its id)", 200)),
                                query("before", S::whole("Only changes older than this number", 1, INT64_C(1) << 53)),
                                query("limit", S::whole("How many at most", 1, 1000))
                            }));
    entries.push_back(entry(K::Reads, "list_installs", "Installation logs",
                            "The installations a machine did, and which have a log.", "GET",
                            "/admin/machines/*/installs", { machine() }, "installs"));
    entries.push_back(entry(K::Reads, "get_install_log", "One installation log",
                            "What an installation wrote, in pieces of base64: go on with `after` while `more` is true.",
                            "GET", "/admin/machines/*/installs/*/output",
                            { machine(), path("log", "The log's id (from list_installs)."), after() }));
    entries.push_back(entry(K::Reads, "get_wake_plan", "Wake plan",
                            "Which machines could wake these sleeping ones over the network, with hardware addresses.",
                            "GET", "/admin/wake", { query("machines", names("Machine ids").needed()) }));
    entries.push_back(
        entry(K::Again, "set_machine_about", "Tag or describe a machine",
              "Sets one machine's tags or its note. Give `tags` to replace all of them, or `add` and `remove`.", "PUT",
              "/admin/machines/*/about",
              {
                  machine(), body("tags", names("All its tags from now on", 200)),
                  body("add", names("Tags to add", 200)), body("remove", names("Tags to take away", 200)),
                  body("note", S::text("A note of at most 500 characters", 2000))
              }));
    entries.push_back(entry(K::Again, "tag_machines", "Tag machines",
                            "Adds tags to several machines, or takes them away.", "POST", "/admin/tags",
                            {
                                body("machines", names("Machine ids").needed()), body("add", names("Tags to add", 200)),
                                body("remove", names("Tags to take away", 200))
                            }));
    entries.push_back(
        entry(K::Destroys, "forget_machine", "Forget a machine",
              "Removes a machine that is offline, with its history, tags and exceptions. This can't be undone.",
              "DELETE", "/admin/machines/*", { machine() }));
    entries.push_back(
        entry(K::Destroys, "set_machine_access", "Shut a machine out",
              "Whether a machine may talk to this server: open, shut, or again (it has to join again with a new key).",
              "POST", "/admin/machines/*/access",
              { machine(), body("access", S::choice("What it may", { "open", "shut", "again" }).needed()) }));
    entries.push_back(entry(K::Reads, "get_enrollment", "Joining machines",
                            "Codes machines can join with (never their secrets), and the machines that joined.", "GET",
                            "/admin/enrollment"));
    entries.push_back(entry(K::Destroys, "remove_enrollment_code", "End a joining code",
                            "No machine can join with this code any more.", "DELETE", "/admin/enrollment/codes/*",
                            { path("code", "The code's id (from get_enrollment).") }));

    entries.push_back(entry(
        K::Reads, "get_fleet_summary", "Fleet summary",
        "How the products are spread: versions, failures and machines that are behind.", "GET", "/admin/fleet",
        {
            query("product", S::text("Only this product", 100)), query("channel", S::text("Only this channel", 100)),
            query("stale_days", S::whole("A machine is stale after so many days without a word (7)", 0, 3650))
        },
        "products"));
    entries.push_back(entry(K::Reads, "get_audit_log", "The server's record",
                            "Who did what on this server, the oldest first. Without `after`: the last entries.", "GET",
                            "/admin/audit",
                            {
                                query("after", S::whole("Only entries after this number", 0, INT64_C(1) << 53)),
                                query("limit", S::whole("How many at most (100)", 1, 500))
                            }));
    entries.push_back(entry(K::Reads, "list_help_requests", "Help requests",
                            "People at the machines who asked for help, with what they wrote.", "GET", "/admin/help",
                            { query("closed", S::flag("Also those that are settled")) }, "requests"));
    entries.push_back(
        entry(K::Again, "answer_help_request", "Take or close a help request",
              "Says that somebody looks after a help request, or that it is settled. The person who asked sees it.",
              "POST", "/admin/help/*",
              {
                  path("request", "Its number (from list_help_requests)."),
                  body("state", S::choice("What it is now", { "taken", "closed" }).needed())
              }));

    entries.push_back(entry(
        K::Reads, "get_compliance", "Compliance",
        "Each rule with how many machines pass, fail, are excepted or unknown, and the failing ones with evidence.",
        "GET", "/admin/compliance", {}, "rules"));
    entries.push_back(entry(K::Reads, "get_compliance_history", "Compliance over time",
                            "How many machines passed and failed over time.", "GET", "/admin/compliance/history",
                            { query("rule", S::text("Only this rule (its id)", 40)) }));
    entries.push_back(
        entry(K::Reads, "list_rules", "Rules",
              "The compliance rules as they are stored. A rule's fix has its script only for a key that reads scripts.",
              "GET", "/admin/rules", {}, "rules", E::listRules));
    entries.push_back(
        entry(K::Reads, "get_rule_language", "Rule language",
              "How conditions and rules are written: objects, fields, types and operators. Read it before writing one.",
              "", "", {}, "", E::ruleLanguage));
    entries.push_back(entry(
        K::Destroys, "set_rule", "Add or change a rule",
        "Adds one compliance rule, or replaces the one with the same id. The others stay. Machines are judged by it at once.",
        "PUT", "/admin/rules",
        {
            body("text",
                 S::text("One rule in the rule language, such as: rule disk-space \"10 GB free\": disk.free >= 10 GB",
                         8192)
                     .needed()),
            revision("list_rules"),
            body(
                "fix",
                S::open(
                    "What a person could approve to put it right: {\"interpreter\": \"sh\", \"script\": \"...\"} or {\"packages\": {...}}. Null takes it away; left out, it stays.")
                    .orNull()),
            body(
                "notice",
                S::text(
                    "Advice of at most 200 characters for whoever sits at a machine that fails. Null takes it away; left out, it stays.",
                    800)
                    .orNull())
        },
        "", E::setRule));
    entries.push_back(entry(K::Destroys, "remove_rule", "Remove a rule",
                            "Removes one compliance rule, with its exceptions.", "PUT", "/admin/rules",
                            { body("id", S::text("The rule's id", 40).needed()), revision("list_rules") }, "",
                            E::removeRule));
    entries.push_back(entry(K::Reads, "list_exceptions", "Exceptions",
                            "Machines that are let off a rule for a time, with the reason.", "GET", "/admin/exceptions",
                            {}, "exceptions"));
    entries.push_back(
        entry(K::Again, "make_exception", "Let a machine off a rule", "One machine need not meet one rule until a day.",
              "PUT", "/admin/exceptions/*/*",
              {
                  path("rule", "The rule's id."), machine(), body("reason", S::text("Why, on one line", 1000).needed()),
                  body("until", S::text("The last day, such as 2027-03-01; a year at most", 10).needed())
              }));
    entries.push_back(entry(K::Destroys, "end_exception", "End an exception", "The rule counts for that machine again.",
                            "DELETE", "/admin/exceptions/*/*", { path("rule", "The rule's id."), machine() }));

    entries.push_back(entry(K::Reads, "list_alerts", "Alerts",
                            "Alerts that are open now, the newest first, and what is silenced.", "GET", "/admin/alerts",
                            {}, "alerts"));
    entries.push_back(entry(
        K::Again, "acknowledge_alerts", "Acknowledge alerts", "Says that somebody has seen these alerts.", "POST",
        "/admin/alerts/acknowledge",
        { body("alerts", S::list("Their numbers (from list_alerts)", S::whole("", 1, INT64_C(1) << 53)).needed()) }));
    entries.push_back(entry(
        K::Again, "silence_alerts", "Silence alerts",
        "No alerts for a machine, or for a tag, until a time. An empty `until` ends that.", "POST",
        "/admin/alerts/silence",
        {
            body("machine", S::text("A machine's id: this or `tag`", 200)),
            body("tag", S::text("A tag: this or `machine`", 200)),
            body("until", S::text("A time such as 2027-03-01T08:00:00Z, at most 90 days ahead; \"\" ends the silence", 40)
                              .needed())
        }));
    entries.push_back(
        entry(K::Reads, "get_alert_settings", "Alert settings",
              "When there is an alert, and who is told how. Never the mail password or the webhook's secret.", "GET",
              "/admin/alerts/settings"));
    entries.push_back(entry(
        K::Again, "set_alert_limits", "Change when there is an alert",
        "Changes what causes an alert and the quiet hours. What is left out stays. Who is told, and through which mail server or webhook, only a person changes.",
        "PUT", "/admin/alerts/settings",
        {
            body("contact", S::object("A machine without a word",
                                      {
                                          { "on", S::flag("").needed() },
                                          { "minutes", S::whole("After so long", 1, 100'000).needed() },
                                          { "tag", S::text("Only machines with this tag, \"\" = all", 200).needed() }
                                      })),
            body("rules", S::list("All rules that cause an alert, and after how many minutes",
                                  S::object("",
                                  {
                                      { "rule", S::text("The rule's id", 40).needed() },
                                      { "minutes", S::whole("", 0, 100'000).needed() }
                                  }),
                                  200)),
            body("help", S::flag("Somebody asks for help")),
            body("rights", S::flag("Somebody became an administrator for a time")),
            body("trust", S::flag("A machine doesn't take the newest trust file")),
            body("quiet", S::object("Hours without a message",
            {
                { "on", S::flag("").needed() },
                { "from", S::text("22:00", 5).needed() },
                { "to", S::text("07:00", 5).needed() }
            }))
        },
        "", E::setAlertLimits));

    entries.push_back(
        entry(K::Reads, "list_categories", "Categories",
              "What machines are sorted by (role, site, ...), with the values and how many machines have each.", "GET",
              "/admin/machine-categories"));
    entries.push_back(entry(
        K::Destroys, "set_category", "Add or change a category",
        "Adds a category or replaces the one with the same id, with all its values. A value that machines still have can't be left out.",
        "PUT", "/admin/machine-categories",
        {
            body("id", S::text("Lower-case letters, digits, _ or -", 60).needed()),
            body("name", S::text("", 240).needed()),
            body("values",
                 S::list("All its values",
                         S::object("", { { "id", S::text("", 60).needed() }, { "name", S::text("", 240).needed() } }),
                         500)
                     .needed()),
            revision("list_categories")
        },
        "", E::setCategory));
    entries.push_back(entry(K::Destroys, "remove_category", "Remove a category",
                            "Removes a category no machine has a value of.", "PUT", "/admin/machine-categories",
                            { body("id", S::text("", 60).needed()), revision("list_categories") }, "",
                            E::removeCategory));
    entries.push_back(
        entry(K::Again, "set_machine_categories", "Sort machines",
              "Gives machines values of categories. That can change their settings and which software they get.",
              "POST", "/admin/machine-categories/values",
              {
                  body("machines", names("Machine ids").needed()),
                  body("set", S::open("{\"<category id>\": \"<value id>\"}, \"\" = not set").needed())
              }));
    entries.push_back(entry(K::Reads, "list_smart_groups", "Smart groups",
                            "Groups of machines that a condition decides about.", "GET", "/admin/smart-groups", {},
                            "groups"));
    entries.push_back(entry(
        K::Destroys, "set_smart_group", "Add or change a smart group",
        "Adds a smart group or replaces the one with the same id. One that an assignment uses decides who gets software.",
        "PUT", "/admin/smart-groups",
        {
            body("id", S::text("Lower-case letters, digits, _ or -", 60).needed()),
            body("name", S::text("", 240).needed()),
            body("where", S::text("A condition in the rule language", 2000).needed()), revision("list_smart_groups")
        },
        "", E::setSmartGroup));
    entries.push_back(entry(K::Destroys, "remove_smart_group", "Remove a smart group",
                            "Removes a smart group that no assignment uses.", "PUT", "/admin/smart-groups",
                            { body("id", S::text("", 60).needed()), revision("list_smart_groups") }, "",
                            E::removeSmartGroup));

    entries.push_back(entry(
        K::Reads, "list_commands", "Commands",
        "Commands that were approved and sent to machines, the newest first, with how they went. `automatic`: no person approved it.",
        "GET", "/admin/commands", {}, "commands"));
    entries.push_back(entry(K::Reads, "get_command_results", "Results of a command",
                            "What became of a command on each machine: outcome, exit code, checks.", "GET",
                            "/admin/commands/*/machines", { command() }, "machines"));
    entries.push_back(entry(K::Reads, "get_command_runs", "Runs of a scheduled script",
                            "The runs of a script that repeats.", "GET", "/admin/commands/*/runs",
                            { command(), query("machine", S::text("Only on this machine (its id)", 200)) }, "runs"));
    entries.push_back(entry(
        K::Reads, "list_schedules", "Schedules",
        "Scripts that run by themselves: when, on how many machines, and how the latest run of each went. Those that still run, or with `ended` the others.",
        "GET", "/admin/schedules", { query("ended", S::choice("1: those that have ended", { "1" })) }, "schedules"));
    entries.push_back(
        entry(K::Reads, "get_command_script", "A command's script",
              "The script a command ran. An encrypted one stays `sealed`: only who approved it can open it.", "GET",
              "/admin/commands/*/script", { command() }));
    entries.push_back(entry(
        K::Reads, "get_command_output", "A command's output",
        "What a script wrote on one machine, in pieces of base64: go on with `after` while `more` is true. What is encrypted can be opened only by who approved the command.",
        "GET", "/admin/commands/*/output",
        { command(), query("machine", S::text("The machine's id", 200).needed()), after() }));
    entries.push_back(entry(K::Reads, "get_command_envelope", "An approved command",
                            "A command as it was approved, with its approvals.", "GET", "/admin/commands/*/envelope",
                            { command() }));
    entries.push_back(entry(K::Reads, "list_jobs", "Scripts still running",
                            "Scripts and jobs that run on machines, or did lately.", "GET", "/admin/jobs",
                            { query("machine", S::text("Only on this machine (its id)", 200)) }, "jobs"));
    entries.push_back(entry(K::Reads, "list_pending_commands", "Commands waiting for a second approval",
                            "Commands that one person approved and that need another one.", "GET", "/admin/pending", {},
                            "pending"));
    entries.push_back(entry(K::Destroys, "decline_pending_command", "Deny a waiting command",
                            "Takes away a command that waits for a second approval. It is not sent.", "POST",
                            "/admin/pending/*/decline", { path("command", "Its id (from list_pending_commands).") }));
    // drafts: a person looks at each, signs it with a key of their own and sends it

    const std::string_view post = "POST";
    const std::string_view drafts = "/admin/drafts";

    entries.push_back(entry(
        K::Changes, "draft_script", "Draft a script",
        "Proposes a script for machines. A person reads it, approves it and sends it, or denies it. What it prints can be read only by that person; you see how it ended.",
        post, drafts,
        draft(with(
            scriptParams(),
            {
                body(
                  "schedule",
                  S::open(
                      "To repeat it: {\"name\", \"kind\": \"daily\", \"at\": \"03:00\", \"window_minutes\", \"until\": a time in UTC}, or in words: {\"name\", \"kind\": \"rule\", \"rule\": \"the last business day at 18:00\" or \"every other Friday at 9am and 5pm\", \"from\": \"2027-01-01\" (what every other counts from), \"window_minutes\", \"until\"}. The answer says what is wrong with it."))
            })),
        "", E::draftOf<McpToolsScript>));
    entries.push_back(entry(
        K::Changes, "draft_install", "Draft an installation",
        "Proposes to install one version of a product on machines.", post, drafts,
        draft(
        {
            body("product", S::text("The product", 100).needed()),
            body("version", S::text("Such as 2.1.0", 60).needed()),
            body("override_window", S::flag("Also outside the maintenance window")),
            body("accept_license", S::text("The name of a licence the person accepts for these machines", 120))
        }),
        "", E::draftOf<Install>));
    entries.push_back(entry(
        K::Changes, "draft_rollback", "Draft a rollback", "Proposes to go back to the version before, for one product.",
        post, drafts, draft({ body("product", S::text("The product", 100).needed()) }), "", E::draftOf<Rollback>));
    entries.push_back(
        entry(K::Changes, "draft_uninstall", "Draft a removal", "Proposes to remove a product from machines.", post,
              drafts, draft({ body("product", S::text("The product", 100).needed()) }), "", E::draftOf<Uninstall>));
    entries.push_back(
        entry(K::Changes, "draft_packages", "Draft a change of system packages",
              "Proposes to install, remove or update packages of the operating system.", post, drafts,
              draft(
              {
                  body("op", S::choice("What to do",
                  {
                      "install", "remove", "refresh", "upgrade", "system-update", "hold-updates", "release-updates"
                  })
                                 .needed()),
                  body("packages", packageNames()),
                  body("until", S::text("For hold-updates: the last day, 2027-01-31", 10))
              }),
              "", E::draftOf<Packages>));
    entries.push_back(entry(
        K::Changes, "draft_vm", "Draft an action on virtual machines",
        "Proposes to start, stop or snapshot virtual machines that a machine hosts. People make, revert and delete them in the console.",
        post, drafts,
        draft(
        {
            body("op", S::choice("What to do", { "start", "stop", "suspend", "resume", "snapshot" }).needed()),
            body("names", names("Names of the virtual machines", 32).needed()),
            body("snapshot", S::text("For snapshot: its name", 100))
        }),
        "", E::draftOf<Vm>));
    entries.push_back(entry(K::Changes, "draft_message", "Draft a message",
                            "Proposes a message for the people who sit at machines.", post, drafts,
                            draft(
                            {
                                body("title", S::text("", 200).needed()), body("text", S::text("", 4000).needed()),
                                body("urgent", S::flag("It comes to the front"))
                            }),
                            "", E::draftOf<Message>));
    entries.push_back(entry(K::Changes, "draft_fetch", "Draft a download",
                            "Proposes that machines download a file, checked by its SHA-256.", post, drafts,
                            draft(
                            {
                                body("name", S::text("The file's name there", 255).needed()),
                                body("url", S::text("https", 2048).needed()),
                                body("sha256", S::text("64 lower-case hex digits", 64).needed()),
                                body("size", S::whole("In bytes", 1, INT64_C(1) << 36).needed())
                            }),
                            "", E::draftOf<Fetch>));
    entries.push_back(
        entry(K::Changes, "draft_action", "Draft a simple action",
              "Proposes one of: look for updates now, pause or resume updates, restart.", post, drafts,
              draft({ body("what", S::choice("Which", { "check-now", "pause", "resume", "restart" }).needed()) }), "",
              E::draftOf<Plain>));
    entries.push_back(entry(
        K::Reads, "get_draft", "What became of a draft",
        "Whether a draft waits, was sent (with the command's id, for get_command_results), was denied (state declined), or is too old.",
        "GET", "/admin/drafts/*", { path("draft", "Its id.") }));
    entries.push_back(entry(K::Reads, "list_drafts", "Drafts that wait",
                            "Commands that were proposed and that nobody has decided yet.", "GET", drafts, {},
                            "drafts"));
    // commands without a person: signed here by automation, on the machines it was granted for

    const std::string_view run = "/admin/automation/run";

    entries.push_back(entry(
        K::Reads, "get_automation", "Automation",
        "Whether commands can run without a person approving them: which actions and machines, how many in an hour, and whether somebody stopped it.",
        "GET", "/admin/automation"));
    entries.push_back(entry(
        K::Destroys, "run_script", "Run a script now",
        "Runs a script on machines at once, with nobody looking first. Only with the machines and actions that get_automation lists; for anything else use draft_script.",
        post, run, now(scriptParams()), "", E::runOf<McpToolsScript>));
    entries.push_back(entry(K::Destroys, "run_install", "Install now",
                            "Installs one version of a product on machines at once, with nobody looking first.", post,
                            run,
                            now(
                            {
                                body("product", S::text("The product", 100).needed()),
                                body("version", S::text("Such as 2.1.0", 60).needed()),
                                body("override_window", S::flag("Also outside the maintenance window"))
                            }),
                            "", E::runOf<Install>));
    entries.push_back(entry(K::Destroys, "run_rollback", "Roll back now",
                            "Goes back to the version before of one product at once, with nobody looking first.", post,
                            run, now({ body("product", S::text("The product", 100).needed()) }), "",
                            E::runOf<Rollback>));
    entries.push_back(entry(
        K::Destroys, "run_packages", "Change system packages now",
        "Installs, removes or updates packages of the operating system at once, with nobody looking first.", post, run,
        now(
        {
            body("op",
                 S::choice("What to do", { "install", "remove", "refresh", "upgrade", "system-update" }).needed()),
            body("packages", packageNames())
        }),
        "", E::runOf<Packages>));
    entries.push_back(entry(K::Destroys, "run_action", "Do a simple action now",
                            "One of: look for updates now, restart. At once, with nobody looking first.", post, run,
                            now({ body("what", S::choice("Which", { "check-now", "restart" }).needed()) }), "",
                            E::runOf<Plain>));
    entries.push_back(entry(K::Changes, "control_automatic_command", "Stop, pause or resume an automatic command",
                            "For the work of a command that a run_ tool started, wherever it runs.", post, run,
                            {
                                body("command", S::text("The id that the run_ tool told", 100).needed()),
                                body("op", S::choice("What to do", { "stop", "pause", "resume" }).needed()),
                                body("reason", S::text("Why", 1000).needed())
                            },
                            "", E::control));
    entries.push_back(entry(
        K::Reads, "get_automatic_output", "Output of an automatic script",
        "What a script that run_script started wrote on one machine, in pieces of base64: go on with `after` while `more` is true or `final` is false. `sealed` says whether it is whole and from the machine.",
        "GET", "/admin/automation/runs/*/output",
        { command(), query("machine", S::text("The machine's id", 200).needed()), after() }));
    entries.push_back(entry(
        K::Again, "stop_automation", "Stop automation",
        "Approves no more commands without a person, and takes back those that no machine has fetched yet. Only an admin turns it on again, in the console.",
        post, "/admin/automation/stop"));
    // versions, software and settings: the changes are signed by the server

    entries.push_back(entry(
        K::Reads, "get_policy", "Versions and rollouts",
        "The approved policy: which version each channel gets, rollouts, pins, recalls, schedules. `base` is needed to change it.",
        "", "", {}, "", E::policy));
    entries.push_back(entry(
        K::Destroys, "change_policy", "Change versions and rollouts",
        "Changes the policy, which the server approves. Machines follow it by themselves, all machines of the channel or group. Each change is {\"do\": ...} with: promote (product, channel, version, rollout? 0-100), rollout (product, channel, rollout), "
        "options (product, channel, install_at?, predownload?, next?, force_after_hours?), recall (product, version, to?: nobody gets it any more; machines that have it go back only once a person approves that), unrecall (product, version), pin (product, who \"machine:<id>\" or \"host-group:<name>\", version), unpin (product, who), "
        "schedule (product, group, schedule), clear-schedule (product, group), override (product, platform, channel, version), clear-override (product, platform, channel), expire (days), renew, resign (approves it once more).",
        "POST", "/admin/policy",
        {
            body("base", S::text("`base` of get_policy", 64).needed()),
            body("changes", S::list("Done in this order, all or none", S::open(""), 100).needed())
        },
        "", E::changePolicy));
    entries.push_back(
        entry(K::Reads, "get_rollout", "How a rollout goes",
              "How a version, or some commands, went on the machines. Give `product` and `version`, or `commands`.",
              "GET", "/admin/rollout",
              {
                  query("product", S::text("", 100)), query("version", S::text("", 100)),
                  query("after", S::whole("Only reports since this time (Unix seconds)", 0, INT64_C(1) << 53)),
                  query("commands", names("Ids of commands", 100))
              }));
    entries.push_back(entry(
        K::Reads, "list_releases", "Releases",
        "The releases in the update folder and which are in use; under `followed`, how it stands with packages whose releases are fetched from GitHub.",
        "GET", "/admin/releases", {}, "releases"));
    entries.push_back(entry(K::Again, "check_releases", "Look for releases",
                            "Looks on GitHub now for new releases of the packages that are fetched from there. "
                            "list_releases says what came of it.",
                            "POST", "/admin/releases/check"));
    entries.push_back(
        entry(K::Destroys, "remove_release", "Remove a release",
              "Deletes a release that no channel names. This can't be undone.", "DELETE", "/admin/releases/*/*",
              { path("product", "The product."), path("tag", "The release's tag (from list_releases).") }));
    entries.push_back(entry(
        K::Reads, "get_catalog", "Software catalogue",
        "The approved catalogue: which software machines may get, by packages, categories and collections. `base` is needed to change it.",
        "", "", {}, "", E::catalog));
    entries.push_back(entry(
        K::Destroys, "change_catalog", "Change the catalogue",
        "Changes the catalogue, which the server approves. Each change is {\"do\": ...} with: describe (package, fields: only texts and pictures), remove (package), category (id, name, parent?), remove-category (id), "
        "collection (id, name, summary?, packages), remove-collection (id), expire (days), resign (approves it once more). New software needs a grant that a person approves.",
        "POST", "/admin/catalog",
        {
            body("base", S::text("`base` of get_catalog", 64).needed()),
            body("changes", S::list("Done in this order, all or none", S::open(""), 100).needed())
        },
        "", E::changeCatalog));
    entries.push_back(entry(K::Reads, "list_assignments", "Assigned software",
                            "Which software is put on which machines, and on how many it is.", "GET",
                            "/admin/assignments", {}, "assignments"));
    entries.push_back(entry(K::Reads, "get_assignment", "One assignment",
                            "One assignment with every machine and why software is missing there.", "GET",
                            "/admin/assignments/*", { path("assignment", "Its number (from list_assignments).") },
                            "rows"));
    entries.push_back(entry(K::Reads, "preview_assignment", "Which machines a target reaches",
                            "The machines a target reaches now. Use it before make_assignment.", "POST",
                            "/admin/assignments/preview", { body("target", target()) }));
    entries.push_back(entry(
        K::Changes, "make_assignment", "Assign software",
        "Puts software of the catalogue on machines, which install it by themselves. Show the person how many machines preview_assignment found before you do this.",
        "POST", "/admin/assignments",
        {
            body("packages", names("Packages of the catalogue: this or `collection`", 200)),
            body("collection", S::text("A collection's id", 100)), body("target", target()),
            body("standing", S::flag("Also machines that match later").needed()),
            body("required", S::flag("People there can't remove it; only with `standing`")),
            body("reach",
                 S::whole("How many machines preview_assignment said. If it would be more by now, it is refused.", 0,
                          1'000'000)
                     .needed())
        }));
    entries.push_back(entry(
        K::Changes, "confirm_assignment", "Let an assignment reach more",
        "A standing assignment newly matches many machines (`asks`) and waits: yes, those too.", "POST",
        "/admin/assignments/*/confirm",
        {
            path("assignment", "Its number."),
            body("reach", S::whole("`asks` of the assignment. If it would be more by now, it is refused.", 0, 1'000'000)
                              .needed())
        }));
    entries.push_back(entry(K::Changes, "retry_assignment", "Try an assignment again",
                            "Machines where the software is missing try again.", "POST", "/admin/assignments/*/retry",
                            { path("assignment", "Its number.") }));
    entries.push_back(entry(K::Destroys, "end_assignment", "End an assignment",
                            "Ends an assignment. What is installed stays.", "DELETE", "/admin/assignments/*",
                            { path("assignment", "Its number.") }));
    entries.push_back(entry(K::Reads, "list_software_requests", "Software requests",
                            "Software that people at the machines asked for, with what they wrote.", "GET",
                            "/admin/software-requests", {}, "requests"));
    entries.push_back(entry(K::Changes, "answer_software_request", "Answer a software request",
                            "Approves a request, and the software is installed there, or denies it.", "POST",
                            "/admin/software-requests/*",
                            {
                                path("request", "Its number (from list_software_requests)."),
                                body("approve", S::flag("Yes or no").needed())
                            }));
    entries.push_back(
        entry(K::Reads, "list_settings", "Settings of machines",
              "What the fleet sets on all machines, by category, by group and on single ones. Later layers win.", "GET",
              "/admin/machine-settings", {}, "layers"));
    entries.push_back(entry(
        K::Reads, "get_machine_settings", "One machine's settings",
        "What is set on one machine, where it comes from, and what it said about it; for those of the operating system also how each stands (system).",
        "GET", "/admin/machine-settings/machines/*", { machine() }));
    entries.push_back(entry(
        K::Reads, "list_system_settings", "How the operating system's settings stand",
        "For each machine that keeps them (system.apply): firewall, screen lock, updates, services, files and values, whether each is in place, and why not.",
        "GET", "/admin/machine-settings/states", {}, "machines"));
    entries.push_back(entry(K::Reads, "list_waiting_settings", "Settings waiting for a person",
                            "Protected settings that count only once a person has approved them in the console.", "GET",
                            "/admin/machine-settings/waiting", {}, "files"));
    entries.push_back(
        entry(K::Reads, "get_settings_reference", "Which settings there are",
              "Every setting the fleet can set, its type, its limits, and whether a person has to approve it.", "", "",
              {}, "", E::settingsReference));
    entries.push_back(entry(
        K::Destroys, "change_machine_settings", "Change settings of machines",
        "Changes settings for all machines (scope fleet, name \"\"), a category's value, a host group or one machine. The server approves everyday ones and machines take them at once; protected ones wait for a person.",
        "PUT", "/admin/machine-settings",
        {
            body("scope", S::choice("For whom", { "fleet", "category", "group", "machine" }).needed()),
            body("name",
                 S::text("The category's value (role.kiosk), the group or the machine's id; \"\" for the fleet", 200)
                     .needed()),
            body("set", S::open("{\"<setting>\": value}, null = no longer set here (get_settings_reference)").needed())
        },
        "", E::changeSettings));
    entries.push_back(entry(K::Destroys, "order_settings_groups", "Order the groups of settings",
                            "Which group's settings win: the last one does.", "PUT", "/admin/machine-settings",
                            { body("order", names("All groups that have settings, in order", 1000).needed()) }));

    entries.push_back(entry(K::Reads, "get_trust", "Trust file",
                            "The approved file that says whose approval counts for what.", "GET", "/admin/trust"));
    entries.push_back(entry(K::Reads, "get_server_approver", "The server's approvals",
                            "Whether this server can approve, as whom, and until when.", "GET", "/admin/signer"));
    entries.push_back(
        entry(K::Reads, "list_approval_requests", "Requests for certificates",
              "Who waits for a certificate or for a change of the trust file. A person with the root answers them.",
              "GET", "/admin/requests"));
    return entries;
}

const std::vector<McpTools::Entry>& McpTools::all()
{
    static const std::vector<Entry> table = made();

    return table;
}

const std::vector<McpTools::Left>& McpTools::leftOut()
{
    static constexpr std::string_view own = "a person's own sign-in, not a tool's";
    static constexpr std::string_view raise = "a leaked key must not turn itself into a lasting way in";
    static constexpr std::string_view root = "needs the root, or a person's key";
    static constexpr std::string_view live = "stays connected; live control is for people";
    static constexpr std::string_view command = "only a person approves a command";
    static const std::vector<Left> list =
    {
        {
            "GET",
            "/admin/sign-in",
            own
        },
        {
            "POST",
            "/admin/session",
            own
        },
        {
            "POST",
            "/admin/session/code",
            own
        },
        {
            "POST",
            "/admin/session/sso/start",
            own
        },
        {
            "POST",
            "/admin/session/sso/finish",
            own
        },
        {
            "POST",
            "/admin/session/renew",
            own
        },
        {
            "DELETE",
            "/admin/session",
            own
        },
        {
            "GET",
            "/admin/session",
            own
        },
        {
            "POST",
            "/admin/session/password",
            own
        },
        {
            "POST",
            "/admin/session/confirm",
            own
        },
        {
            "POST",
            "/admin/session/two-factor",
            own
        },
        {
            "POST",
            "/admin/session/two-factor/confirm",
            own
        },
        {
            "POST",
            "/admin/session/two-factor/remove",
            own
        },
        {
            "POST",
            "/admin/session/two-factor/recovery-codes",
            own
        },
        {
            "PUT",
            "/admin/session/operator-key",
            own
        },
        {
            "GET",
            "/admin/session/all",
            own
        },
        {
            "DELETE",
            "/admin/session/all/*",
            own
        },
        {
            "GET",
            "/admin/access-keys",
            raise
        },
        {
            "POST",
            "/admin/access-keys",
            raise
        },
        {
            "DELETE",
            "/admin/access-keys/*",
            raise
        },
        {
            "GET",
            "/admin/accounts",
            raise
        },
        {
            "POST",
            "/admin/accounts",
            raise
        },
        {
            "PUT",
            "/admin/accounts/*",
            raise
        },
        {
            "POST",
            "/admin/accounts/*/password",
            raise
        },
        {
            "POST",
            "/admin/accounts/*/reset-two-factor",
            raise
        },
        {
            "POST",
            "/admin/accounts/*/link",
            raise
        },
        {
            "GET",
            "/admin/accounts/*/sessions",
            raise
        },
        {
            "DELETE",
            "/admin/accounts/*/sessions/*",
            raise
        },
        {
            "GET",
            "/admin/settings",
            raise
        },
        {
            "PUT",
            "/admin/settings",
            raise
        },
        {
            "POST",
            "/admin/enrollment/codes",
            "its secret is made on a person's computer"
        },
        {
            "POST",
            "/admin/machines/*/vouch",
            root
        },
        {
            "POST",
            "/admin/signer",
            root
        },
        {
            "POST",
            "/admin/automation/replace",
            root
        },
        {
            "POST",
            "/admin/automation/resume",
            "somebody stopped it: a person decides"
        },
        {
            "POST",
            "/admin/trust",
            root
        },
        {
            "POST",
            "/admin/requests",
            root
        },
        {
            "DELETE",
            "/admin/requests/*",
            root
        },
        {
            "POST",
            "/admin/machine-settings/signed",
            root
        },
        {
            "POST",
            "/admin/commands",
            command
        },
        {
            "POST",
            "/admin/pending",
            command
        },
        {
            "POST",
            "/admin/pending/*/cosign",
            command
        },
        {
            "POST",
            "/admin/drafts/*/decline",
            "a person decides about a draft"
        },
        {
            "POST",
            "/admin/drafts/*/sent",
            "a person decides about a draft"
        },
        {
            "GET",
            "/admin/live",
            live
        },
        {
            "POST",
            "/admin/live",
            live
        },
        {
            "GET",
            "/admin/desk",
            live
        },
        {
            "POST",
            "/admin/desk/ticket",
            live
        },
        {
            "POST",
            "/admin/uploads",
            "large files: updraftctl does it"
        },
        {
            "PUT",
            "/admin/uploads/*/*",
            "large files: updraftctl does it"
        },
        {
            "DELETE",
            "/admin/uploads/*",
            "large files: updraftctl does it"
        },
        {
            "POST",
            "/admin/icons",
            "pictures: the console does it"
        },
        {
            "GET",
            "/admin/releases/source",
            "it goes with the token for GitHub"
        },
        {
            "PUT",
            "/admin/releases/source",
            "it takes the token for GitHub"
        },
        {
            "POST",
            "/admin/alerts/test",
            "it connects to an address somebody names"
        },
    };

    return list;
}

const McpTools::Entry* McpTools::find(std::string_view name)
{
    const auto matches = [&](const Entry& e)
    {
        return e.tool.name == name;
    };

    const auto it = std::find_if(all().begin(), all().end(), matches);

    return it == all().end() ? nullptr : &*it;
}

const updraft::accounts::Endpoint* McpTools::endpoint(const Entry& e)
{
    const auto& table = updraft::accounts::EndpointTable::all();

    const auto matches = [&](const auto& one)
    {
        return one.method == e.method && one.pattern == e.pattern;
    };

    const auto it = std::ranges::find_if(table, matches);

    return it == table.end() ? nullptr : &*it;
}

McpTools::Request McpTools::plain(std::string_view method, std::string_view path, const Json& body)
{
    Request request;
    request.method = method;
    request.path = path;

    if (!body.isNull())
    {
        request.body = body.dump();
    }

    return request;
}

// One segment and nothing else, so an argument can't lead to another endpoint.
bool McpTools::pathPart(const std::string& s)
{
    const auto matches = [](unsigned char c)
    {
        return c == '/' || c < 0x20 || c == 0x7f;
    };

    return !s.empty() && s != "." && s != ".." && std::ranges::none_of(s, matches);
}

std::string McpTools::queryText(const Json& argument)
{
    std::vector<std::string> words;

    for (const Json& one : argument.array())
    {
        words.push_back(one.asString());
    }

    return argument.isArray()    ? Text::join(words, ",")
           : argument.isBool()   ? (argument.asBool() ? "1" : "")
           : argument.isNumber() ? std::to_string(argument.asInt())
                                 : argument.asString();
}

std::optional<McpTools::Request> McpTools::request(const Entry& entry, const Json& arguments, std::string* why)
{
    std::string path(entry.pattern);
    std::string query;
    std::size_t at = 0;
    Json sent = Json::Object{};

    for (const Param& param : entry.params)
    {
        const Json& argument = arguments[param.name];
        const std::string& as = param.as.empty() ? param.name : param.as;

        if (param.place == Place::Path && !pathPart(argument.asString()))
        {
            *why = param.name + " is not valid";

            return std::nullopt;
        }

        if (param.place == Place::Path)
        {
            at = path.find('*', at);
            path.replace(at, 1, argument.asString());
            at += argument.asString().size();
            continue;
        }

        if (!arguments.contains(param.name))
        {
            continue;
        }

        if (param.place == Place::Body)
        {
            sent.set(as, argument);
            continue;
        }

        if (const std::string text = queryText(argument); !text.empty())
        {
            query += (query.empty() ? "" : "&") + as + "=" + Url::percentEncode(text);
        }
    }

    Request request = plain(entry.method, path, entry.method == "GET" || entry.method == "DELETE" ? Json() : sent);
    request.query = updraft::http::Query::parse(query);

    return request;
}
