#include "AlertsCommand.h"
#include "TokenFile.h"
#include "AccessKeysCommand.h"
#include "HelpCommand.h"
#include "ChangesCommand.h"
#include "CareCommand.h"
#include "SortingCommand.h"
#include "AssignCommand.h"
#include "AutomationCommand.h"
#include "MachinesCommand.h"
#include "NamedMachines.h"
#include "Question.h"
#include "DoctorCommand.h"
#include "EnrolCommand.h"
#include "Fleet.h"
#include "FleetProfile.h"
#include "BundleCommand.h"
#include "CertCommand.h"
#include "SecondApproval.h"
#include "DraftsCommand.h"
#include "TrustOption.h"
#include "HttpSync.h"
#include "ResultsCommand.h"
#include "RolloutCommand.h"
#include "RulesCommand.h"
#include "Login.h"
#include "PackagesOption.h"
#include "SchedulesCommand.h"
#include "ScriptOption.h"
#include "TimesOption.h"
#include "SealedCommand.h"
#include "WakeCommand.h"
#include "WindowsFiles.h"

#include "updraft/results/FleetCsv.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/SecretPrompt.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/MachineTags.h"
#include "updraft/fleet/AuditRecord.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/Removed.h"
#include "updraft/fleet_client/ServerText.h"
#include "updraft/keys/ApprovalKey.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <thread>
#include <utility>

using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::base::Text;
using updraft::fleet_client::ServerText;

namespace
{

constexpr int kOk = 0, kFail = 1, kUsage = 2;
constexpr std::size_t kShortestId = 6; // what counts as the start of a machine id

// The admin API of one server, with one token.
class Admin
{
public:
    Admin(std::string server, std::string token)
        : m_server(std::move(server)),
          m_token(std::move(token))
    {}

    // One call; nullopt (and *error) when it can't be made or the server says no. `raw` leaves the text as the server sent
    // it, for an answer that is not printed.
    std::optional<Json> call(const std::string& method, const std::string& path, const std::string& body,
                             std::string* error, const std::map<std::string, std::string>& query = {},
                             bool raw = false) const
    {
        const auto cleaned = [raw](const std::string& text)
        {
            Json j = Json::parse(text).value_or(Json());
            return raw ? j : ServerText::clean(j);
        }; // it goes to a terminal

        const auto u = updraft::base::Url::parse(m_server);
        if (!u || (u->scheme() != "https" && u->scheme() != "http"))
        {
            *error = "--server must be an http(s) URL";
            return std::nullopt;
        }

        std::string base = m_server.substr(0, m_server.find_first_of("?#"));

        while (!base.empty() && base.back() == '/')
        {
            base.pop_back();
        }

        std::string q;

        for (const auto& [k, v] : query)
        {
            q += (q.empty() ? "?" : "&") + updraft::base::Url::percentEncode(k) + "=" +
                 updraft::base::Url::percentEncode(v);
        }

        updraft::io::HttpRequest req;
        req.method = method;
        req.url = base + path + q;
        req.body = body;
        req.setHeader("Authorization", "Bearer " + m_token); // redirects are not followed: the token stays here

        if (!body.empty())
        {
            req.setHeader("Content-Type", "application/json");
        }

        req.timeoutMs = 30000;
        HttpSync::Reply r = HttpSync::run(req);
        Json o = cleaned(r.body);

        if (r.status == 401 && o["renew"].asBool() && renew(base))
        { // refused before anything was done, so asking again repeats nothing
            r = HttpSync::run(req);
            o = cleaned(r.body);
        }

        if (r.status == 403 && o["confirm"].asBool() && confirm(base))
        { // the server signs only for somebody who showed a code lately
            r = HttpSync::run(req);
            o = cleaned(r.body);
        }

        answered = r.status != 0 && r.error.empty();

        if (r.status == 401)
        {
            *error =
                "the fleet server refused the token (--token-file), or your sign-in has ended (updraftctl fleet login)";
            return std::nullopt;
        }

        if (r.status != 200 || !r.error.empty())
        {
            *error = r.status && r.error.empty() ? Text::trimmed("fleet server: HTTP " + std::to_string(r.status) +
                                                                 " " + ServerText::line(o["message"].asString()))
                                                 : r.error;
            if (r.status == 403 && o["confirm"].asBool())
            {
                *error += " Run it in a terminal, or sign in again first (updraftctl fleet login).";
            }

            return std::nullopt;
        }

        return o;
    }

    mutable bool answered = false; // the last call got an answer, whatever it said

private:
    // Asks for the code, up to three times. Without a terminal there is nobody to ask: a program uses an access key.
    bool confirm(const std::string& base) const
    {
        using updraft::base::SecretPrompt;

        for (int tries = 0; tries < 3 && SecretPrompt::interactive(); ++tries)
        {
            std::string why;
            const auto code = SecretPrompt::read("Code from your authenticator app, or a recovery code", &why);

            if (!code || code->empty())
            {
                return false;
            }

            updraft::io::HttpRequest req;
            req.method = "POST";
            req.url = base + "/admin/session/confirm";
            req.body = Json().set("code", *code).dump();
            req.setHeader("Authorization", "Bearer " + m_token);
            req.setHeader("Content-Type", "application/json");
            req.timeoutMs = 30000;
            const HttpSync::Reply r = HttpSync::run(std::move(req));

            if (r.status == 200)
            {
                return true;
            }

            std::cerr << ServerText::line(Json::parse(r.body).value_or(Json())["message"].asString()) << "\n";

            if (r.status != 400)
            {
                return false;
            }
        }

        return false;
    }

    // A company sign-in the provider has to confirm again.
    bool renew(const std::string& base) const
    {
        updraft::io::HttpRequest req;
        req.method = "POST";
        req.url = base + "/admin/session/renew";
        req.setHeader("Authorization", "Bearer " + m_token);
        req.timeoutMs = 30000;
        return HttpSync::run(std::move(req)).status == 200;
    }

    std::string m_server, m_token;
};

std::string num(const Json& v)
{
    return std::to_string(v.asInt());
}

std::string padded(std::string s, std::size_t width)
{
    return s.size() < width ? s + std::string(width - s.size(), ' ') : s;
}

int fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kFail;
}

void printJson(const Json& j)
{
    std::cout << j.dump(4) << "\n";
}

// Work that cannot be undone (going back to a snapshot, deleting one) is signed only after a clear yes: --confirm with
// the snapshot's name, or the name typed at the question. An answer that does not come (no terminal) is a no.
class Confirmation
{
public:
    // Such a command is also short-lived: sent to a host that is away, it must not lose a day's later work.
    static bool needed(const updraft::fleet::Vms& vms)
    {
        return std::any_of(vms.vms.begin(), vms.vms.end(),
                           [](const auto& e)
                           {
                               return updraft::fleet::Vms::needsConfirmation(e.op);
                           });
    }

    static bool given(const updraft::fleet::Vms& vms, const std::vector<std::string>& confirmed)
    {
        for (const auto& e : vms.vms)
        {
            if (!updraft::fleet::Vms::needsConfirmation(e.op) ||
                std::find(confirmed.begin(), confirmed.end(), e.snapshot) != confirmed.end())
            {
                continue;
            }

            std::cerr << updraft::fleet::Vms::warning(e) << "\nType the snapshot's name (" << e.snapshot
                      << ") to go on: " << std::flush;

            std::string answer;
            if (std::getline(std::cin, answer) && Text::trimmed(answer) == e.snapshot)
            {
                continue;
            }

            std::cerr << "\nnot confirmed: nothing was approved or sent (--confirm " << e.snapshot
                      << " answers this in a script)\n";
            return false;
        }

        return true;
    }
};

// push --snapshot-first NAME --snapshot-vm VM: the snapshot as its own signed command to the VM's host, before the push.
struct SnapshotFirst
{
    std::string name, host;
    std::vector<std::string> vms;

    static bool wanted(const CommandLine& p)
    {
        return p.isSet("snapshot-first") || p.isSet("snapshot-vm") || p.isSet("vm-host");
    }

    // nullopt, with the reason printed, when the options do not add up.
    static std::optional<SnapshotFirst> from(const CommandLine& p, updraft::fleet::CommandAction action)
    {
        using A = updraft::fleet::CommandAction;

        const auto machines = p.values("machine");
        SnapshotFirst s
        {
            p.value("snapshot-first"),
            p.isSet("vm-host")     ? p.value("vm-host")
            : machines.size() == 1 ? machines[0]
                                   : std::string(),
            p.values("snapshot-vm")
        };

        if (action == A::CheckNow || action == A::Pause || action == A::Resume || action == A::Job)
        {
            return no("--snapshot-first goes with a push that changes something");
        }

        if (s.name.empty() || s.vms.empty())
        {
            return no("a snapshot first needs --snapshot-first NAME and --snapshot-vm VM (repeatable)");
        }

        if (s.host.empty())
        {
            return no(
                "name the machine that runs the VM: --vm-host ID (or push to exactly one --machine, the VM's host)");
        }

        return s;
    }

    updraft::fleet::BuiltCommand build(std::int64_t last, int minutes) const
    {
        updraft::fleet::CommandTarget t;
        t.machines = { host };
        return updraft::fleet::CommandBuilder::buildVmOp(updraft::fleet::VmEntry::Op::Snapshot, vms, t,
                                                         updraft::base::Time::now(), last, minutes, name);
    }

    // The command that goes back, to copy; never run by itself, because everything since the snapshot would be lost.
    std::string revertCommand(const CommandLine& p) const
    {
        std::string c = "updraftctl fleet push --server " + Text::shellQuote(p.value("server")) +
                        (p.isSet("key") ? " --key " + Text::shellQuote(p.value("key")) : std::string()) +
                        " --machine " + Text::shellQuote(host) + " --action vm --op revert";

        for (const std::string& v : vms)
        {
            c += " --vm " + v;
        }

        return c + " --snapshot " + name;
    }

private:
    static std::optional<SnapshotFirst> no(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return std::nullopt;
    }
};

// The verbs, one handler each.
class Verbs
{
public:
    explicit Verbs(const CommandLine& p)
        : m_p(p),
          m_admin(p.value("server"), FleetCommand::tokenFor(p.value("server"), p.value("token-file")))
    {}

    int machines() const
    {
        std::string why;

        if (m_p.isSet("where") && m_p.isSet("tag"))
        {
            std::cerr << "error: give --where or --tag, not both\n";
            return kUsage;
        }

        const std::string where = condition();
        const bool search = m_p.isSet("where") || !where.empty();
        const auto r = search ? found(where, &why) : m_admin.call("GET", "/admin/machines", {}, &why);

        if (!r)
        {
            return fail(why);
        }

        if (m_p.isSet("json"))
        {
            printJson(*r);
            return kOk;
        }

        const auto& ms = (*r)["machines"].array();

        if (search)
        {
            std::cerr << summary(*r) << "\n";
        }

        if (m_p.isSet("csv"))
        {
            std::cout << updraft::results::FleetCsv::machines((*r)["machines"]);
            return kOk;
        }
        else if (ms.empty())
        {
            std::cout << "no machines yet\n";
        }

        for (const Json& m : ms)
        {
            const Json& c = m["compliance"];
            std::vector<std::string> products;

            for (const Json& pv : m["products"].array())
            {
                products.push_back(pv["product"].asString() + ' ' + pv["installed"].asString());
            }

            const std::string& label = m["label"].asString();
            std::cout << m["id"].asString() << "  " << padded(m["presence"].asString(), 8) << "  "
                      << (label.empty() ? "-" : label) << "  [" << Text::join(products, ", ") << "]  pass "
                      << num(c["pass"]) << " fail " << num(c["fail"]) << " unknown " << num(c["unknown"]) << tagsOf(m)
                      << "\n";
        }

        return kOk;
    }

    int compliance() const
    {
        std::string why;
        const auto r = m_admin.call("GET", "/admin/compliance", {}, &why);

        if (!r)
        {
            return fail(why);
        }

        if (m_p.isSet("json"))
        {
            printJson(*r);
            return kOk;
        }

        const auto& rules = (*r)["rules"].array();

        if (m_p.isSet("csv"))
        {
            return complianceCsv((*r)["rules"]);
        }

        if (rules.empty())
        {
            std::cout << "no compliance rules (PUT /admin/rules, or add one in the console)\n";
            return kOk;
        }

        bool anyFail = false;

        for (const Json& o : rules)
        {
            std::cout << o["id"].asString() << ": pass " << num(o["pass"]) << ", fail " << num(o["fail"])
                      << ", unknown " << num(o["unknown"])
                      << (o["excepted"].asInt() ? ", excepted " + num(o["excepted"]) : std::string()) << "   "
                      << o["title"].asString() << "\n";

            for (const Json& f : o["failing"].array())
            {
                std::cout << "    " << f["machine"].asString() << "  " << f["evidence"].asString() << "\n";
                anyFail = true;
            }

            for (const Json& f : o["excepted_machines"].array())
            {
                std::cout << "    " << f["machine"].asString() << "  excepted until " << f["until"].asString() << ": "
                          << f["reason"].asString() << "\n";
            }
        }

        return m_p.isSet("fail-on-noncompliant") && anyFail ? kFail : kOk; // for scripts and CI
    }

    int complianceCsv(const Json& rules) const
    {
        std::cout << updraft::results::FleetCsv::compliance(rules);
        const bool anyFail = std::any_of(rules.array().begin(), rules.array().end(),
                                         [](const Json& r)
                                         {
                                             return r["fail"].asInt() > 0;
                                         });
        return m_p.isSet("fail-on-noncompliant") && anyFail ? kFail : kOk;
    }

    int runs() const
    {
        std::string why, query = m_p.isSet("machine") ? m_p.values("machine").front() : std::string();
        const auto r = m_admin.call("GET", "/admin/commands/" + m_p.value("command") + "/runs", {}, &why,
                                    query.empty() ? std::map<std::string, std::string>()
                                                  : std::map<std::string, std::string>{ { "machine", query } });

        if (!r)
        {
            return fail(why);
        }

        if (m_p.isSet("json"))
        {
            std::cout << r->dump() << "\n";
            return kOk;
        }

        std::cout << (*r)["name"].asString() << "\n";

        if ((*r)["runs"].size() == 0)
        {
            std::cout << "it has not run yet\n";
        }

        for (const Json& x : (*r)["runs"].array())
        {
            std::cout << x["received"].asString() << "  " << x["machine"].asString() << "  " << x["outcome"].asString()
                      << (x["code"].asString().empty() ? "" : " (" + x["code"].asString() + ")") << "  "
                      << x["command"].asString() << "\n";
        }

        return kOk;
    }

    int push() const
    {
        using namespace updraft::fleet;
        const auto action = CommandCodec::actionFromName(m_p.value("action"));

        if (!action)
        {
            std::cerr
                << "error: --action must be install, rollback, uninstall, check-now, pause, resume, run-script, fetch, netboot, packages, vm, job, macro, restart, collect, wake, message or local-account\n";
            return kUsage;
        }

        if (const std::string bad = ResultsCommand::badOptions(m_p); !bad.empty())
        {
            std::cerr << "error: " << bad << "\n";
            return kUsage;
        }

        Script script;

        if (*action == CommandAction::RunScript && !readScript(&script))
        {
            return kUsage;
        }

        std::optional<TaskSchedule> times;

        if (std::string bad; TimesOption::wanted(m_p))
        {
            times = *action == CommandAction::RunScript ? TimesOption::read(m_p, updraft::base::Time::now(), &bad)
                                                        : std::nullopt;

            if (!times)
            {
                std::cerr << "error: " << (bad.empty() ? "only a script can run at times of its own" : bad) << "\n";
                return kUsage;
            }

            if (times->kind == TaskSchedule::Kind::Rule)
            {
                std::cerr << "next runs, by each machine's own clock:\n"
                          << TimesOption::nextRuns(*times, updraft::base::Time::now(), 6);
            }
        }

        UserMessage message;

        if (std::string bad; *action == CommandAction::Message && !MessageOption::read(m_p, &message, &bad))
        {
            std::cerr << "error: " << bad << "\n";
            return kUsage;
        }

        AccountChange account_;

        if (*action == CommandAction::LocalAccount && !readAccount(&account_))
        {
            return kUsage;
        }

        Fetch fetch;

        if (*action == CommandAction::Fetch && !readFetch(&fetch))
        {
            return kUsage;
        }

        Netboot netboot;

        if (*action == CommandAction::Netboot && !readProfiles(&netboot))
        {
            return kUsage;
        }

        Packages packages;

        if (*action == CommandAction::Packages && !readPackages(&packages))
        {
            return kUsage;
        }

        Vms vms;

        if (*action == CommandAction::Vm && !readVms(&vms))
        {
            return kUsage;
        }

        JobControl job;

        if (*action == CommandAction::Job && !readJob(&job))
        {
            return kUsage;
        }

        if (*action == CommandAction::Collect && m_p.values("entry").empty() && m_p.values("vm").empty())
        {
            std::cerr
                << "error: collect needs --entry NAME (a name in the machine's collect.entries) or --vm NAME (a picture of its screen)\n";
            return kUsage;
        }

        Macro macro;

        if (*action == CommandAction::Macro && !readMacro(m_p.value("macro"), &macro))
        {
            return kUsage;
        }

        Wake wake;
        wake.macs = m_p.values("mac");
        CommandTarget target;

        if (const int rc = readTarget(&target); rc != kOk)
        {
            return rc;
        }

        const bool guarded = SnapshotFirst::wanted(m_p);
        const auto first = guarded ? SnapshotFirst::from(m_p, *action) : std::nullopt;

        if ((guarded && !first) || !Confirmation::given(vms, m_p.values("confirm")))
        {
            return kUsage;
        }

        const auto key = updraft::keys::ApprovalKey::find(m_p.value("key"));

        if (!key.ok())
        {
            std::cerr << "error: " << key.error << "\n";
            return kUsage;
        }

        std::string why;
        const bool needsTwo = m_p.isSet("two-people");
        const auto trust = TrustOption::find(m_p, TrustOption::fromServer(m_p.value("server")), &why);
        const std::string account = trust ? TrustOption::accountOf(*trust, key.key) : std::string();
        updraft::fleet::Command lasts;
        lasts.action = *action;
        lasts.localAccount = account_;

        if (trust)
        {
            why = SecondApproval::pushProblem(*trust, *action, key.key, needsTwo, lasts.unusuallyLong());
        }

        // the snapshot is waited for here, which a second person's review could make take hours
        if (why.empty() && guarded && needsTwo)
        {
            why = "--snapshot-first can't be used with --two-people: push the snapshot on its own, then this command";
        }

        if (why.empty() && guarded)
        {
            why = SecondApproval::pushProblem(*trust, CommandAction::Vm, key.key, false);
        }

        const bool script_ = *action == CommandAction::RunScript;

        const Collect collect
        {
            m_p.values("entry"),
            m_p.values("vm")
        };

        if (!why.empty())
        {
            std::cerr << "error: " << why << "\n";
            return kUsage;
        }

        const auto existing = m_admin.call("GET", "/admin/commands", {}, &why);

        if (!existing)
        {
            return fail(why);
        }

        const int minutes = m_p.isSet("valid-for")                 ? std::atoi(m_p.value("valid-for").c_str())
                            : guarded || Confirmation::needed(vms) ? kGuardedMinutes
                            : *action == CommandAction::Macro      ? CommandBuilder::kMacroMinutes
                            : *action == CommandAction::Wake       ? CommandBuilder::kWakeMinutes
                                                                   : 24 * 60;
        const auto sealed =
            script_ ? SealedCommand::prepare(m_p, { m_p.value("server"), m_p.value("token-file") }, &why) : nullptr;

        if (script_ && !sealed)
        {
            return fail(why);
        }

        const auto buildClear = [&](std::int64_t last)
        {
            const auto now = updraft::base::Time::now();

            if (times)
            {
                return CommandBuilder::scheduled(CommandBuilder::buildScript(script, target, now, last, minutes),
                                                 *times);
            }

            return *action == CommandAction::RunScript ? CommandBuilder::buildScript(script, target, now, last, minutes)
                   : *action == CommandAction::Message
                       ? CommandBuilder::buildMessage(message, target, now, last, minutes)
                   : *action == CommandAction::LocalAccount
                       ? CommandBuilder::buildAccount(account_, target, now, last, minutes)
                   : *action == CommandAction::Fetch ? CommandBuilder::buildFetch(fetch, target, now, last, minutes)
                   : *action == CommandAction::Netboot
                       ? CommandBuilder::buildNetboot(netboot, target, now, last, minutes)
                   : *action == CommandAction::Packages
                       ? CommandBuilder::buildPackages(packages, target, now, last, minutes)
                   : *action == CommandAction::Vm  ? CommandBuilder::buildVms(vms, target, now, last, minutes)
                   : *action == CommandAction::Job ? CommandBuilder::buildJob(job, target, now, last, minutes)
                   : *action == CommandAction::Collect
                       ? CommandBuilder::buildCollect(collect, target, now, last, minutes)
                   : *action == CommandAction::Wake ? CommandBuilder::buildWake(wake, target, now, last, minutes)
                   : *action == CommandAction::Macro
                       ? CommandBuilder::buildMacro(macro, target, now, last, minutes)
                       : CommandBuilder::build(*action, m_p.value("product"), m_p.value("version"), target,
                                               m_p.isSet("override-window"), now, last, minutes,
                                               m_p.value("accept-license"));
        };

        const auto build = [&](std::int64_t last)
        {
            auto b = buildClear(last);

            if (b.command)
            {
                b.command->account = account; // before it is sealed: what is sealed is checked whole
            }

            if (needsTwo)
            {
                b = CommandBuilder::byTwoPeople(b);
            }

            return sealed ? sealed->seal(std::move(b), key.key, *trust, m_p.isSet("leave-out")) : b;
        };

        const auto waiting =
            needsTwo ? m_admin.call("GET", "/admin/pending", {}, &why) : std::nullopt; // their serials are taken too
        std::int64_t last = std::max(highestSerial(*existing, account),
                                     waiting ? SecondApproval::highestWaitingSerial(*waiting, account) : 0);
        auto built = build(last);

        if (built.command && sealed && !sealed->agreed(target, m_p.isSet("leave-out")))
        {
            return fail("not approved");
        }

        if (built.command && first)
        { // the push is known to be good before the snapshot is asked for
            if (const int rc = snapshotFirst(*first, key.key, account, &last); rc != kOk)
            {
                return rc;
            }

            built = build(last);
        }

        if (!built.command)
        {
            std::cerr << "error: " << built.error << "\n";
            return kUsage;
        }

        if (needsTwo)
        {
            return pushFirst(built, key.key);
        }

        const std::string envelope = CommandSigner::sign(*built.command, key.key);

        if (envelope.empty())
        {
            return fail("could not approve the command with that key");
        }

        if (m_p.isSet("dry-run"))
        {
            std::cout << envelope << "\n";
            return kOk;
        }

        const auto sent = m_admin.call("POST", "/admin/commands", envelope, &why);

        if (!sent)
        {
            return fail(why);
        }

        const auto reader = SealedCommand::reader(m_p, &why);

        if (!reader)
        {
            return fail(why + " (the command was sent)");
        }

        if (sealed)
        {
            reader->expect((*sent)["id"].asString());
        }

        std::ostream& say = m_p.isSet("wait") ? std::cerr : std::cout; // with --wait, stdout is the results alone
        say << "queued " << (*sent)["id"].asString() << " (serial " << built.command->serial
            << "); machines pick it up at their next report\n";

        if (*action == CommandAction::Job)
        {
            say << "the agent answers under " << (*sent)["id"].asString() << "; the work's own result shows under "
                << job.command << "\n";
        }

        if (first)
        {
            return afterPush(*first, (*sent)["id"].asString(), *reader);
        }

        if (times)
        {
            say << "runs " << times->describe()
                << ", in each machine's own time; see all: updraftctl fleet schedules; how it went: updraftctl fleet runs --server "
                << Text::shellQuote(m_p.value("server")) << " --command " << (*sent)["id"].asString() << "\n";
        }

        if (!times && *action != CommandAction::Message && *action != CommandAction::LocalAccount &&
            *action != CommandAction::CheckNow && *action != CommandAction::Pause && *action != CommandAction::Resume &&
            *action != CommandAction::Job && *action != CommandAction::Wake)
        {
            say << "follow it: updraftctl fleet output --server " << Text::shellQuote(m_p.value("server"))
                << " --command " << (*sent)["id"].asString() << " --machine " << oneMachine(target) << " --follow\n";
        }

        if (*action == CommandAction::Collect)
        {
            say << "then save them: updraftctl fleet files --server " << Text::shellQuote(m_p.value("server"))
                << " --command " << (*sent)["id"].asString() << " --machine " << oneMachine(target)
                << (updraft::keys::ApprovalKey::available({}) ? "" : " --key FILE") << " --out FILE.tar\n";
        }

        if (*action == CommandAction::Macro)
        {
            say << "it runs only on machines that report within " << minutes
                << " minute(s); --valid-for changes that\n";
        }

        if (m_p.isSet("wait"))
        {
            return ResultsCommand::afterPush(m_p, (*sent)["id"].asString(), reader);
        }

        return kOk;
    }

    static std::string oneMachine(const updraft::fleet::CommandTarget& t)
    {
        return t.machines.size() == 1 ? t.machines[0] : "ID";
    }

    // Who the push is for. A condition or a tag is judged now and becomes the machines it holds for: only names are signed.
    int readTarget(updraft::fleet::CommandTarget* target) const
    {
        target->all = m_p.isSet("all");
        target->groups = m_p.values("group");
        target->machines = m_p.values("machine");
        const bool search = m_p.isSet("where") || m_p.isSet("tag");

        if (int(target->all) + int(!target->groups.empty()) + int(!target->machines.empty()) + int(m_p.isSet("where")) +
                int(m_p.isSet("tag")) !=
            1)
        {
            std::cerr
                << "error: choose exactly one of --all, --group G (repeatable), --machine ID (repeatable), --tag T (repeatable), --where CONDITION\n";
            return kUsage;
        }

        if (!search)
        {
            return kOk;
        }

        std::string why;
        const auto r = found(condition(), &why);

        if (!r)
        {
            return fail(why);
        }

        for (const Json& m : (*r)["machines"].array())
        {
            target->machines.push_back(m["id"].asString());

            if (!m["evidence"].asString().empty())
            {
                std::cerr << "  " << m["id"].asString() << "  "
                          << (m["label"].asString().empty() ? "-" : m["label"].asString()) << "  "
                          << m["evidence"].asString() << "\n";
            }
        }

        std::cerr << summary(*r) << "\n";

        if (target->machines.empty())
        {
            return fail("no machine matches: nothing was approved or sent");
        }

        std::cerr << "The fleet server says that these match:\n";
        NamedMachines::read(m_p, { m_p.value("server"), m_p.value("token-file") }).show(target->machines);
        return Question::yes("Approve it for them?") ? kOk : fail("not approved");
    }

    // --where, or --tag as a condition; "" for neither.
    std::string condition() const
    {
        return m_p.isSet("where") ? m_p.value("where") : updraft::fleet::MachineTags::condition(m_p.values("tag"));
    }

    std::optional<Json> found(const std::string& where, std::string* why) const
    {
        return FleetCommand::find(m_p.value("server"),
                                  FleetCommand::tokenFor(m_p.value("server"), m_p.value("token-file")), where, why);
    }

    static std::string tagsOf(const Json& m)
    {
        std::string out;

        for (const Json& t : m["tags"].array())
        {
            out += " #" + t.asString();
        }

        return out.empty() ? out : " " + out;
    }

    static std::string summary(const Json& r)
    {
        const auto n = r["machines"].size();
        const std::string unknown =
            r["undetermined"].asInt() > 0 ? ", " + num(r["undetermined"]) + " can't be judged" : std::string();
        return std::to_string(n) + (n == 1 ? " machine matches" : " machines match") + unknown;
    }

    // fleet output: the script's output so far (stdout here, stderr on stderr), then its result. --follow waits for the end.
    // fleet installs --machine ID: the machine's recent installs and their log ids, newest first.
    int installs() const
    {
        const auto machines = m_p.values("machine");

        if (machines.size() != 1)
        {
            std::cerr << "error: installs needs one --machine ID\n";
            return kUsage;
        }

        std::string why;
        const auto list = m_admin.call("GET", "/admin/machines/" + machines[0] + "/installs", {}, &why);

        if (!list)
        {
            return fail(why);
        }

        if (m_p.isSet("json"))
        {
            printJson(*list);
            return kOk;
        }

        if ((*list)["installs"].array().empty())
        {
            std::cout << "no install logs from this machine (it needs report.install_logs)\n";
        }

        if (const auto kept = (*list)["kept_days"].asInt(); kept > 0)
        {
            std::cerr << "(entries older than " << updraft::fleet::Removed::days(kept) << " are removed)\n";
        }

        for (const Json& i : (*list)["installs"].array())
        {
            std::cout << i["started"].asString() << "  " << i["product"].asString() << " " << i["version"].asString()
                      << "  " << i["kind"].asString() << "  " << i["state"].asString() << "  " << i["log"].asString()
                      << "\n";
        }

        return kOk;
    }

    // fleet output --log: an install's log instead (report.install_logs; the log ids come from fleet installs).
    int output() const
    {
        const std::string id = m_p.value("command"), log = m_p.value("log");
        const auto machines = m_p.values("machine");

        if (id.empty() == log.empty() || machines.size() != 1)
        {
            std::cerr << "error: output needs --command ID or --log ID, and one --machine ID\n";
            return kUsage;
        }

        std::string why;
        const auto reader = SealedCommand::reader(m_p, &why);

        if (!reader)
        {
            std::cerr << "error: " << why << "\n";
            return kUsage;
        }

        const int rc = follow(id, log, machines[0], m_p.isSet("follow") ? kForever : 0, reader.get(),
                              !id.empty() && automatic(id, *reader));
        return rc == kPending ? kFail : rc;
    }

    // Automation signed it, so no key here opens what it wrote; the server does. That the server says so is only the reason to look.
    bool automatic(const std::string& id, updraft::sealed_script::PageReader& reader) const
    {
        std::string why;
        const auto a = m_admin.call("GET", "/admin/commands/" + id + "/machines", {}, &why);
        return a && (*a)["automatic"].asBool() && approvedByAutomation(id, reader);
    }

    bool approvedByAutomation(const std::string& id, updraft::sealed_script::PageReader& reader) const
    {
        std::string why;
        const auto approvedAs = m_admin.call("GET", updraft::sealed_script::PageReader::envelopePath(id), {}, &why);
        return approvedAs && reader.automatic(id, *approvedAs);
    }

    // The output as it comes and then the result; kPending when it has not ended after `minutes` (0: no waiting).
    int follow(const std::string& id, const std::string& log, const std::string& machine, int minutes,
               updraft::sealed_script::PageReader* reader = nullptr, bool automatic = false) const
    {
        const auto until = std::chrono::steady_clock::now() + std::chrono::minutes(minutes);
        std::string path = log.empty() ? updraft::sealed_script::PageReader::outputPath(id, automatic)
                                       : "/admin/machines/" + machine + "/installs/" + log + "/output";
        std::int64_t after = 0;
        std::string told;
        for (bool looked = false;;)
        {
            std::string why;
            auto page = log.empty() ? m_admin.call("GET", path, {}, &why,
                                                   { { "machine", machine }, { "after", std::to_string(after) } })
                                    : m_admin.call("GET", path, {}, &why, { { "after", std::to_string(after) } });

            if (!page && minutes == kGuardedMinutes && std::chrono::steady_clock::now() < until)
            { // one lost answer does not end an hour's wait
                std::this_thread::sleep_for(std::chrono::seconds(3));
                continue;
            }

            if (!page)
            {
                return notKnown(why);
            }

            if (reader && log.empty())
            {
                page = ServerText::clean(
                    reader->read(path + "?machine=" + machine + "&after=" + std::to_string(after), std::move(*page)));
            }

            if (reader && (*page)["sealed"].asString() == "unproven" && !std::exchange(looked, true))
            { // clear text: what was signed says how to read it
                path = updraft::sealed_script::PageReader::outputPath(id, approvedByAutomation(id, *reader));
                continue;
            }

            const bool gone = after == 0 && saidRemoved(*page, "the output was ");
            const std::string note = (*page)["sealed"].asString();

            if (!note.empty() && note != std::exchange(told, note))
            {
                std::cerr << "(" << updraft::sealed_script::PageReader::text(note)
                          << ")\n"; // before the text it is about
            }

            for (const Json& c : (*page)["chunks"].array())
            {
                if (c["stream"].asString() != "file" && c["stream"].asString() != "sealed")
                {
                    (c["stream"].asString() == "err" ? std::cerr : std::cout) << c["data"].asString() << std::flush;
                }
            }

            if (gone && (*page)["final"].asBool() && (*page)["removed"]["unfinished"].asInt() > 0)
            {
                return kFail; // it never said how it ended
            }

            after = (*page)["next"].asInt(after);

            if ((*page)["more"].asBool())
            {
                continue;
            }

            if ((*page)["final"].asBool() && (note == "forged" || note == "missing" || note == "server-part"))
            {
                return kFail;
            }

            if ((*page)["final"].asBool())
            {
                return log.empty() ? result(id, machine, (*page)["truncated"].asBool())
                                   : installResult(machine, log, gone);
            }

            if (minutes == 0)
            {
                std::cerr << "(still running)\n";
                return kOk;
            }

            if (std::chrono::steady_clock::now() >= until)
            {
                return kPending;
            }

            std::this_thread::sleep_for(std::chrono::seconds(3));
        }
    }

    int files() const
    {
        return BundleCommand::save(m_p,
                                   [this](const std::string& path, std::string* why)
                                   {
                                       return FleetCommand::call(
                                           m_p.value("server"),
                                           FleetCommand::tokenFor(m_p.value("server"), m_p.value("token-file")), "GET",
                                           path, {}, why);
                                   });
    }

    int pending() const { return withTrust(&SecondApproval::pending); }

    int approve() const { return withTrust(&SecondApproval::approve); }

    int deny() const { return secondApprover().deny(); }

    int status() const
    {
        const int stale = m_p.isSet("stale-days") ? std::atoi(m_p.value("stale-days").c_str()) : 7;
        const double maxRate = m_p.isSet("max-failure-rate") ? std::atof(m_p.value("max-failure-rate").c_str()) : 0.05;
        std::string why;
        const auto s = FleetCommand::summary(m_p.value("server"),
                                             FleetCommand::tokenFor(m_p.value("server"), m_p.value("token-file")),
                                             m_p.value("product"), m_p.value("channel"), stale, &why);

        if (!s)
        {
            return fail(why);
        }

        if (m_p.isSet("json"))
        {
            printJson(*s);
            return kOk;
        }

        const auto& products = (*s)["products"].array();

        if (products.empty())
        {
            std::cout << "no reports yet\n";
            return kOk;
        }

        for (const Json& pr : products)
        {
            printProduct(pr, stale, maxRate);
        }

        if (const auto kept = (*s)["reports_kept_days"].asInt(); kept > 0)
        {
            std::cout << "(reports older than " << updraft::fleet::Removed::days(kept)
                      << " are removed: the counts cover what is kept)\n";
        }

        return kOk;
    }

    // fleet audit: the newest entries of the server's own record, or with --after N everything since entry N.
    int audit() const
    {
        using updraft::fleet::AuditPage;
        std::string why;
        std::map<std::string, std::string> q;

        for (const char* name : { "after", "limit" })
        {
            if (m_p.isSet(name))
            {
                q[name] = m_p.value(name);
            }
        }

        if (!updraft::fleet::AuditQuery::parse(m_p.value("after"), m_p.value("limit"), &why))
        {
            std::cerr << "error: --" << why << "\n";
            return kUsage;
        }

        std::cerr
            << "The server's own record. Whoever runs the server can change it, so it can be wrong or incomplete.\n";

        for (bool first = true;; first = false)
        {
            const auto answer = m_admin.call("GET", "/admin/audit", {}, &why, q);

            if (!answer)
            {
                return fail(why);
            }

            const auto page =
                AuditPage::fromJson(*answer, &why); // untrusted text: nothing in it may drive the terminal

            if (!page)
            {
                return fail("the server's answer is not a record: " + why);
            }

            if (first)
            {
                auditRange(*page);
            }

            if (m_p.isSet("json"))
            {
                printJson(page->toJson());
            }
            else
            {
                for (const auto& e : page->entries)
                {
                    printEntry(e);
                }
            }

            if (!page->more || !m_p.isSet("after") || m_p.isSet("limit"))
            {
                return kOk;
            }

            q["after"] = std::to_string(page->next);
        }
    }

private:
    static constexpr int kGuardedMinutes =
        60; // how long a snapshot, and a push after one, is waited for and valid; also a revert
    static constexpr int kForever = 10 * 365 * 24 * 60;
    static constexpr int kPending = -1; // no result that says how it went: never taken for a failure

    static int notKnown(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return kPending;
    }

    // The snapshot command signed, sent and waited for. Anything but kOk means the push must not go out. *last becomes the
    // highest serial the server holds then.
    int snapshotFirst(const SnapshotFirst& s, const std::string& key, const std::string& account,
                      std::int64_t* last) const
    {
        using namespace updraft::fleet;
        auto built = s.build(*last, kGuardedMinutes);

        if (!built.command)
        {
            std::cerr << "error: " << built.error << "\n";
            return kUsage;
        }

        built.command->account = account;
        const std::string envelope = CommandSigner::sign(*built.command, key);

        if (envelope.empty())
        {
            return fail("could not approve the command with that key");
        }

        *last = built.command->serial;

        if (m_p.isSet("dry-run"))
        {
            std::cout << envelope << "\n";
            return kOk;
        }

        std::string why;
        const auto sent = m_admin.call("POST", "/admin/commands", envelope, &why);

        if (!sent)
        {
            return fail(why + "; the push was not sent");
        }

        const std::string id = (*sent)["id"].asString();
        std::cout << "queued " << id << ": snapshot " << s.name << " of " << Text::join(s.vms, ", ") << "; waiting for "
                  << s.host << " (at most " << kGuardedMinutes << " minutes)" << std::endl;
        const int rc = follow(id, {}, s.host, kGuardedMinutes);

        if (rc == kPending)
        {
            return fail(
                "no result for the snapshot; the push was not sent. A snapshot already under way may still finish: updraftctl fleet output --command " +
                id + " --machine " + s.host);
        }

        if (rc != kOk)
        {
            return fail("no confirmed snapshot; the push was not sent");
        }

        const auto now = m_admin.call("GET", "/admin/commands", {}, &why);

        if (!now)
        {
            return fail(why + "; the snapshot was taken, the push was not sent");
        }

        *last = std::max(*last, highestSerial(*now, account));
        return kOk;
    }

    // Waits for the machines the push names, then says how to go back: as the next step when it failed.
    int afterPush(const SnapshotFirst& s, const std::string& id, updraft::sealed_script::PageReader& reader) const
    {
        bool failed = false, open = m_p.values("machine").empty(); // a push to groups or everyone is not waited for

        for (const std::string& machine : m_p.values("machine"))
        {
            const int one = follow(id, {}, machine, kGuardedMinutes, &reader);

            if (one == kPending)
            {
                std::cerr << "how it went on " << machine << " is not known: updraftctl fleet output --command " << id
                          << " --machine " << machine << "\n";
            }

            failed = failed || one == kFail;
            open = open || one == kPending;
        }

        const int rc = failed || (open && !m_p.values("machine").empty()) ? kFail : kOk;
        std::cout
            << (failed ? "the push did not succeed. Next step, to go back to the snapshot:\n  "
                : open
                    ? "the result of the push is not known yet: look at it first. Only if it went badly, go back to the snapshot with:\n  "
                    : "if it turns out badly, go back to the snapshot with:\n  ")
            << s.revertCommand(m_p) << "\n"
            << "that loses everything in the VM since the snapshot, and it asks first. While the push is still valid ("
            << id << "), a VM that went back may take it again.\n";
        return rc;
    }

    static void printEntry(const updraft::fleet::AuditEntry& e)
    {
        const std::string details = e.details();
        std::cout << e.id << "  " << e.ts << "  " << padded(e.outcome, 7) << "  " << e.title()
                  << (e.subject.empty() ? "" : " " + e.subject) << (details.empty() ? "" : ": " + details) << "\n";
    }

    // What the answer does not hold: entries the server aged out before the first one asked for.
    void auditRange(const updraft::fleet::AuditPage& p) const
    {
        std::int64_t after = 0;

        if (p.entries.empty() && p.first == 0)
        {
            std::cerr << "(nothing recorded yet)\n";
        }

        if (p.keptDays > 0)
        {
            std::cerr << "(entries older than " << updraft::fleet::Removed::days(p.keptDays) << " are removed)\n";
        }

        if (m_p.isSet("after") && Text::toInt64(m_p.value("after"), &after) && p.first > after + 1)
        {
            std::cerr << "(entries " << after + 1 << " to " << p.first - 1 << " are no longer on the server)\n";
        }
    }

    // Says so when the server removed what was asked for, instead of showing nothing.
    static bool saidRemoved(const Json& answer, const char* what)
    {
        const auto gone = updraft::fleet::Removed::fromJson(answer["removed"]);

        if (gone)
        {
            std::cerr << "(" << what << gone->text() << ")\n";
        }

        return gone.has_value();
    }

    // What this account's next command counts on from.
    static std::int64_t highestSerial(const Json& commands, const std::string& account)
    {
        using namespace updraft::fleet;
        return CommandBuilder::highestSerial(commands["commands"], account,
                                             CommandVerifier::highestAllowedSerial(updraft::base::Time::now()));
    }

    SecondApproval::Call admin() const
    {
        return [this](const std::string& method, const std::string& path, const std::string& body, std::string* error)
        {
            return m_admin.call(method, path, body, error);
        };
    }

    // Denying needs no trust file: it signs nothing.
    int withTrust(int (SecondApproval::*verb)() const) const
    {
        std::string why;
        const auto trust = TrustOption::find(m_p, TrustOption::fromServer(m_p.value("server")), &why);
        return trust ? (secondApprover(*trust).*verb)() : fail(why);
    }

    SecondApproval secondApprover(updraft::Trust trust = {}) const
    {
        const auto& words = m_p.positional();
        return SecondApproval(admin(),
        {
            words.size() > 1 ? words[1] : std::string(), m_p.value("key"), std::move(trust), m_p.isSet("yes"),
            m_p.isSet("json")
        });
    }

    int pushFirst(const updraft::fleet::BuiltCommand& built, const std::string& secretKey) const
    {
        if (!built.command)
        {
            std::cerr << "error: " << built.error << "\n";
            return kUsage;
        }

        return SecondApproval::pushFirst(admin(), *built.command, secretKey, m_p.isSet("dry-run"));
    }

    // --script FILE --interpreter NAME [--arg A]... [--timeout-min N] [--check NAME:KIND:VALUE]...
    // --url and the file's identity: --sha256 and --size, or --from-file to take both from a local copy of the same file.
    bool readFetch(updraft::fleet::Fetch* f) const
    {
        f->url = m_p.value("url");
        const auto u = updraft::base::Url::parse(f->url);
        const std::string path = u ? u->path() : std::string();
        f->name = m_p.isSet("name") ? m_p.value("name")
                                    : updraft::base::Url::percentDecode(path.substr(path.find_last_of('/') + 1));

        if (m_p.isSet("from-file"))
        {
            return hashLocal(m_p.value("from-file"), f);
        }

        f->sha256 = updraft::base::Text::lower(m_p.value("sha256"));
        f->size = std::atoll(m_p.value("size").c_str());

        if (f->sha256.empty() || f->size <= 0)
        {
            std::cerr << "error: fetch needs --sha256 HEX and --size BYTES, or --from-file LOCAL_COPY\n";
            return false;
        }

        return true;
    }

    // --profiles FILE: the boot server's whole set of profiles ({"profiles": []} clears it).
    bool readProfiles(updraft::fleet::Netboot* n) const
    {
        std::string why;

        if (!m_p.isSet("profiles"))
        {
            std::cerr
                << "error: netboot needs --profiles FILE (updraftctl fleet netboot example --kind debian --dir D)\n";
            return false;
        }

        if (updraft::fleet::ProfilesFile::read(m_p.value("profiles"), n, &why))
        {
            return true;
        }

        std::cerr << "error: --profiles: " << why << "\n";
        return false;
    }

    bool readPackages(updraft::fleet::Packages* p) const
    {
        std::string why;

        if (PackagesOption::read(m_p, p, &why))
        {
            return true;
        }

        std::cerr << "error: packages: " << why << "\n";
        return false;
    }

    // --op stop|pause|resume --job ID: the work of the command ID (its id, as push printed it).
    bool readJob(updraft::fleet::JobControl* j) const
    {
        const auto op = updraft::fleet::JobControl::opFromName(m_p.value("op"));

        if (!op || !m_p.isSet("job"))
        {
            std::cerr << "error: job needs --op stop|pause|resume and --job COMMAND_ID\n";
            return false;
        }

        j->op = *op;
        j->command = m_p.value("job");
        return true;
    }

    // --op copy --vm NAME --as NEW ... --hypervisor NAME --network NAME: new VMs from one the agent made.
    bool readVmCopy(updraft::fleet::Vms* v) const
    {
        using updraft::fleet::Vms;

        if (m_p.values("vm").size() != 1 || m_p.values("as").empty() || !m_p.isSet("hypervisor") ||
            !m_p.isSet("network"))
        {
            std::cerr << "error: --op copy needs one --vm NAME, --as NEW (repeatable), --hypervisor "
                      << Vms::hypervisorList() << " and --network NAME\n";
            return false;
        }

        std::string why;

        *v = Vms::copies(m_p.value("vm"), m_p.value("hypervisor"), m_p.values("as"), m_p.value("network"),
                         !m_p.isSet("no-start"));
        if (Vms::read(Vms::toJson(*v), v, &why))
        {
            return true;
        }

        std::cerr << "error: " << why << "\n";
        return false;
    }

    // --for 90 (minutes), or --for good. Never a default: the two are too different.
    bool readMinutes(std::optional<int>* out) const
    {
        using updraft::fleet::AccountChange;
        std::int64_t n = 0;

        const std::string text = m_p.value("for");
        if (text != "good" && (!updraft::base::Text::toInt64(text, &n) || !AccountChange::validMinutes(n)))
        {
            std::cerr << "error: --op admin needs --for MINUTES (15 or more) or --for good\n";
            return false;
        }

        *out = int(n);
        return true;
    }

    bool readAccount(updraft::fleet::AccountChange* c) const
    {
        using updraft::fleet::AccountChange;
        const auto op = AccountChange::opFrom(m_p.value("op"));

        if (!op || !m_p.isSet("account"))
        {
            std::cerr << "error: local-account needs --op lock|unlock|admin|no-admin and --account NAME\n";
            return false;
        }

        *c = { *op, m_p.value("account"), std::nullopt };

        if (*op == AccountChange::Op::Admin && !readMinutes(&c->minutes))
        {
            return false;
        }

        if (*op != AccountChange::Op::Admin && m_p.isSet("for"))
        {
            std::cerr << "error: --for belongs to --op admin\n";
            return false;
        }

        const std::string bad = AccountChange::nameProblem(c->name);

        if (!bad.empty())
        {
            std::cerr << "error: " << bad << "\n";
        }

        return bad.empty();
    }

    // --op start|stop|suspend|resume|delete --vm NAME ..., or snapshot|revert|delete-snapshot with --snapshot NAME too: one op
    // on VMs the agent made, with no file.
    bool readVmOp(updraft::fleet::Vms* v) const
    {
        using updraft::fleet::VmEntry;
        using updraft::fleet::Vms;

        if (m_p.value("op") == "copy")
        {
            return readVmCopy(v);
        }

        const auto op = Vms::opFromName(m_p.value("op"));

        if (!op || *op == VmEntry::Op::Create || m_p.values("vm").empty())
        {
            std::cerr
                << "error: vm needs --vms FILE, or --op copy|start|stop|suspend|resume|delete|snapshot|revert|delete-snapshot and --vm NAME\n";
            return false;
        }

        if (Vms::usesSnapshot(*op) != m_p.isSet("snapshot"))
        {
            std::cerr << "error: --snapshot NAME goes with --op snapshot, revert and delete-snapshot, and only those\n";
            return false;
        }

        for (const std::string& name : m_p.values("vm"))
        {
            VmEntry e;
            e.op = *op;
            e.name = name;
            e.snapshot = m_p.value("snapshot");
            v->vms.push_back(std::move(e));
        }

        std::string why;

        if (Vms::read(Vms::toJson(*v), v, &why))
        {
            return true; // before a question is asked about it
        }

        std::cerr << "error: " << why << "\n";
        return false;
    }

    // --vms FILE: {"vms": [...]} or the list itself (updraftctl fleet vm example writes one).
    bool readVms(updraft::fleet::Vms* v) const
    {
        std::string why;

        if (!m_p.isSet("vms") && m_p.isSet("op"))
        {
            return readVmOp(v);
        }

        if (!m_p.isSet("vms"))
        {
            std::cerr << "error: vm needs --vms FILE (updraftctl fleet vm example --dir D)\n";
            return false;
        }

        if (updraft::fleet::VmsFile::read(m_p.value("vms"), v, &why))
        {
            return true;
        }

        std::cerr << "error: --vms: " << why << "\n";
        return false;
    }

public:
    // --macro FILE: mouse and keyboard steps (docs/fleet-console.md).
    static bool readMacro(const std::string& file, updraft::fleet::Macro* m)
    {
        std::string why;

        if (file.empty())
        {
            std::cerr << "error: macro needs --macro FILE\n";
            return false;
        }

        const auto text = updraft::base::Fs::readFile(file, 1 << 20, &why);
        const auto parsed = text ? updraft::fleet::Macro::parse(*text, &why) : std::nullopt;

        if (!parsed)
        {
            std::cerr << "error: " << file << ": " << why << "\n";
            return false;
        }

        *m = *parsed;
        return true;
    }

private:
    static bool hashLocal(const std::string& path, updraft::fleet::Fetch* f)
    {
        std::int64_t size = 0;
        const auto digest = updraft::base::Sha256::file(path, &size);

        if (!digest)
        {
            std::cerr << "error: --from-file: cannot read " << path << "\n";
            return false;
        }

        f->sha256 = updraft::base::Crypto::toHex(*digest);
        f->size = size;
        return true;
    }

    bool readScript(updraft::fleet::Script* s) const
    {
        std::string why;

        if (ScriptOption::read(m_p, s, &why))
        {
            return true;
        }

        std::cerr << "error: " << why << "\n";
        return false;
    }

    int installResult(const std::string& machine, const std::string& log, bool gone = false) const
    {
        std::string why;
        const auto list = m_admin.call("GET", "/admin/machines/" + machine + "/installs", {}, &why);

        if (!list)
        {
            return notKnown(why);
        }

        for (const Json& i : (*list)["installs"].array())
        {
            if (i["log"].asString() != log)
            {
                continue;
            }

            std::cerr << "\n-- " << i["kind"].asString() << " " << i["product"].asString() << " "
                      << i["version"].asString() << ": " << i["state"].asString()
                      << (i["truncated"].asBool() ? ", log truncated" : "") << "\n";
            const std::string& state = i["state"].asString();
            return state == "succeeded"                         ? kOk
                   : state == "failed" || state == "rolledback" ? kFail
                                                                : kPending; // held, handed-off
        }

        return gone ? kFail : notKnown("no such install log");
    }

    int result(const std::string& id, const std::string& machine, bool truncated) const
    {
        std::string why;
        const auto all = m_admin.call("GET", "/admin/commands/" + id + "/machines", {}, &why);

        if (!all)
        {
            return notKnown(why);
        }

        if (saidRemoved(*all, "the command and its results were "))
        {
            return kFail;
        }

        for (const Json& m : (*all)["machines"].array())
        {
            if (m["machine"].asString() != machine)
            {
                continue;
            }

            if (!m["install"].asString().empty())
            {
                return installResult(machine, id); // judged by how the install went
            }

            std::cerr << "\n-- " << m["outcome"].asString()
                      << (m["code"].asString().empty() ? "" : " (" + m["code"].asString() + ")");

            if (const std::string reason = updraft::fleet::Vms::reason(m["code"].asString()); !reason.empty())
            {
                std::cerr << ": " << reason;
            }

            if (m["exit_code"].isNull())
            {
                std::cerr << "\n";
                return m["outcome"].asString() == "applied" ? kOk : kFail;
            }

            std::cerr << ", exit code " << num(m["exit_code"]) << (m["timed_out"].asBool() ? ", timed out" : "") << ", "
                      << num(m["bytes"]) << " byte(s)" << (truncated ? ", output truncated" : "") << "\n";

            for (const Json& c : m["checks"].array())
            {
                std::cerr << "   " << (c["pass"].asBool() ? "pass " : "FAIL ") << c["name"].asString() << "\n";
            }

            return m["outcome"].asString() == "applied" ? kOk : kFail;
        }

        return notKnown("no result from that machine yet");
    }

    // "<a> ×<n>" for each entry of a list, joined.
    static std::string counted(const Json& list, const std::string& name, const std::string& count,
                               const std::string& sep)
    {
        std::vector<std::string> parts;

        for (const Json& v : list.array())
        {
            parts.push_back(v[name].asString() + " ×" + num(v[count]));
        }

        return Text::join(parts, sep);
    }

    static void printProduct(const Json& pr, int stale, double maxRate)
    {
        std::cout << pr["product"].asString() << ": " << num(pr["machines"]) << " machine(s)\n";
        std::cout << "  versions:   " << counted(pr["versions"], "version", "machines", "   ") << "\n";

        bool above = false;
        if (const std::string n = FleetCommand::newestVersionLine(pr, maxRate, &above); !n.empty())
        {
            char pct[32];
            std::snprintf(pct, sizeof pct, "%g", maxRate * 100);
            std::cout << "  " << n
                      << (above ? std::string("   <- above ") + pct + "%: consider pausing the rollout" : std::string())
                      << "\n";
        }

        std::vector<std::string> failures, ready;

        for (const Json& f : pr["failures"].array())
        {
            failures.push_back(f["version"].asString() + " " + f["error_code"].asString() + " ×" + num(f["count"]));
        }

        std::cout << "  failures:   " << (failures.empty() ? "none" : Text::join(failures, ", ")) << "\n";
        std::cout << "  rollbacks:  " << num(pr["rollbacks"]) << "\n";

        for (const Json& r : pr["ready"].array())
        {
            ready.push_back(r["version"].asString() + " ×" + num(r["machines"]) + " (" + r["reason"].asString() + ")");
        }

        if (!ready.empty())
        {
            std::cout << "  downloaded: " << Text::join(ready, "   ") << "\n";
        }

        if (const std::string sch = counted(pr["scheduled"], "install_at", "machines", "   "); !sch.empty())
        {
            std::cout << "  installs at: " << sch << "\n";
        }

        const auto& staleList = pr["stale"].array();
        std::cout << "  not seen for " << stale
                  << " day(s): " << (staleList.empty() ? "none" : std::to_string(staleList.size())) << "\n";

        for (const Json& m : staleList)
        {
            std::cout << "    " << m["machine"].asString() << "  " << m["version"].asString() << "  last seen "
                      << m["last_seen"].asString() << "\n";
        }
    }

    const CommandLine& m_p;
    Admin m_admin;
};

// updraftctl fleet macro check FILE: reads a macro as an agent would, without sending it anywhere.
int macro(const std::vector<std::string>& args)
{
    if (args.size() != 2 || args[0] != "check")
    {
        std::cerr << "usage: updraftctl fleet macro check FILE\n";
        return kUsage;
    }

    updraft::fleet::Macro m;

    if (!Verbs::readMacro(args[1], &m))
    {
        return kFail;
    }

    char seconds[32];
    std::snprintf(seconds, sizeof seconds, "%.1f", double(m.durationMs()) / 1000);
    std::cout << "\"" << m.name << "\" OK: " << m.steps.size() << " step(s), " << seconds << " s"
              << (m.repeat > 1 ? " in " + std::to_string(m.repeat) + " passes" : std::string()) << "\n";
    return kOk;
}

// Files into DIR, none of them over one that is already there.
int writeNew(const std::string& dir, const std::vector<std::pair<std::string, std::string>>& files)
{
    std::string why;

    if (!updraft::base::Fs::makeDirs(dir, &why))
    {
        return fail("cannot create " + dir + ": " + why);
    }

    for (const auto& [name, text] : files)
    {
        if (updraft::base::Fs::existsAny(dir + "/" + name))
        {
            return fail(dir + "/" + name + " already exists; nothing was written");
        }
    }

    for (const auto& [name, text] : files)
    {
        if (!updraft::base::Fs::writeFileAtomic(dir + "/" + name, text, &why))
        {
            return fail(why);
        }
    }

    return kOk;
}

// updraftctl fleet netboot example --kind debian|ubuntu|rhel|windows|proxmox --dir DIR [--arch arm64] [--hypervisor vmware|qemu]:
// a profiles file and its answer file to start from. netboot windows-files: WinPE's files out of an install ISO.
int netboot(const std::vector<std::string>& args)
{
    using updraft::fleet::ProfilesFile;

    if (!args.empty() && args[0] == "windows-files")
    {
        return WindowsFiles::run(std::vector<std::string>(args.begin() + 1, args.end()));
    }

    CommandLine p("updraftctl fleet netboot", "Boot profiles for the boot server role");
    p.add({ "kind", "kind", "debian, ubuntu, rhel, windows or proxmox", "" })
        .add({ "dir", "folder", "where to write profiles.json and the answer file", "" })
        .add({ "arch", "arch", "amd64 (default) or arm64", "" })
        .add({ "hypervisor", "name", "vmware or qemu: the guest tools to install (default none)", "" })
        .positionals(1, 1, "example");
    std::string why;
    const bool parsed = p.parse(args, &why) && !p.helpRequested();
    const ProfilesFile::Example e = ProfilesFile::example(p.value("kind"), p.isSet("arch") ? p.value("arch") : "amd64",
                                                          p.isSet("hypervisor") ? p.value("hypervisor") : "none");

    if (!parsed || p.positional()[0] != "example" || e.profiles.empty() || !p.isSet("dir"))
    {
        std::cerr
            << "usage: updraftctl fleet netboot example --kind debian|ubuntu|rhel|windows|proxmox --dir DIR [--arch amd64|arm64] [--hypervisor vmware|qemu]\n"
               "       updraftctl fleet netboot windows-files ISO-OR-FOLDER --dir DIR [--name PREFIX]\n";
        return kUsage;
    }

    const std::string dir = p.value("dir");

    if (const int rc = writeNew(dir, { { "profiles.json", e.profiles }, { e.configName, e.config } }); rc != kOk)
    {
        return rc;
    }

    std::cout << "wrote " << dir << "/profiles.json and " << dir << "/" << e.configName << "\n";

    if (p.value("kind") == "windows")
    {
        std::cout
            << "next: set the MAC, host name and the lab password (REPLACE-ME); copy WinPE's files out of the ISO\n"
            << "      (updraftctl fleet netboot windows-files ISO --dir D), fetch them, the drivers and the tools .zip to the\n"
            << "      boot server, put their SHA-256s in; the boot server needs netboot.windows (wimboot, the share); then\n"
            << "      updraftctl fleet push ... --action netboot --profiles " << dir
            << "/profiles.json --machine BOOT_SERVER_ID\n";
        return kOk;
    }

    std::cout << "next: set the MAC and host name, fetch the kernel and initrd"
              << (p.value("kind") == "ubuntu" ? " and the ISO" : "")
              << " to the boot server (push --action fetch), put their SHA-256s in, then\n"
              << "      updraftctl fleet push ... --action netboot --profiles " << dir
              << "/profiles.json --machine BOOT_SERVER_ID\n";
    return kOk;
}

// What the VM example differs in between hypervisors. Hyper-V VMs start from the network by themselves.
struct VmExample
{
    const char *hypervisor, *arch, *mac, *guestTools, *boot;
};

const VmExample kVmExamples[] =
{
    {
        "fusion",
        "arm64",
        "00:50:56:00:12:34",
        "vmware",
        "ipxe-disk"
    },
    {
        "utm",
        "arm64",
        "52:54:00:12:34:56",
        "qemu",
        "ipxe-disk"
    },
    {
        "libvirt",
        "amd64",
        "52:54:00:12:34:56",
        "qemu",
        "ipxe-disk"
    },
    {
        "hyperv",
        "amd64",
        "00:15:5d:00:12:34",
        "none",
        "disk"
    },
    {
        "tart",
        "arm64",
        "52:54:00:12:34:56",
        "none",
        "disk"
    },
    {
        "virtualbox",
        "amd64",
        "08:00:27:12:34:56",
        "none",
        "ipxe-disk"
    },
    {
        "proxmox",
        "amd64",
        "bc:24:11:12:34:56",
        "qemu",
        "disk"
    },
    {
        "qemu",
        "arm64",
        "52:54:00:12:34:56",
        "qemu",
        "ipxe-disk"
    },
};

// Tart VMs come from a template: there is nothing to install, so no netboot profiles.
int tartExample(Json vm, const std::string& dir)
{
    vm.set("template", "debian-base");
    Json list = Json::Array{};
    list.push(std::move(vm));

    if (const int rc = writeNew(dir, { { "vms.json", Json().set("vms", std::move(list)).dump(2) + "\n" } }); rc != kOk)
    {
        return rc;
    }

    std::cout << "wrote " << dir
              << "/vms.json (lab01, a copy of the owner's template \"debian-base\", on the owner's network \"lab\")\n"
              << "next: updraftctl fleet push ... --action vm --vms " << dir << "/vms.json --machine VM_HOST_ID\n";
    return kOk;
}

// The example's profiles for the VM's own MAC, or the VM would find nothing to install.
std::string profilesFor(const std::string& profiles, const std::string& mac)
{
    const auto doc = Json::parse(profiles);
    Json profile = (*doc)["profiles"].array().front();
    profile.set("mac", mac);
    return Json().set("profiles", Json::Array{ std::move(profile) }).dump(2) + "\n";
}

// updraftctl fleet vm example --dir DIR --hypervisor NAME: a VM list and the netboot profiles that install it (Debian or
// Windows, the hypervisor's guest tools), with the same MAC in both.
int vm(const std::vector<std::string>& args)
{
    using updraft::fleet::ProfilesFile;
    CommandLine p("updraftctl fleet vm", "Virtual machines for the VM host role");
    p.add({ "dir", "folder", "where to write vms.json, profiles.json and the answer file", "" })
        .add({ "hypervisor", "name", updraft::fleet::Vms::hypervisorList(), "" })
        .add({ "guest", "name", "debian (default) or windows", "" })
        .add({ "arch", "name", "arm64 or amd64 (default: arm64 on a Mac's hypervisors, amd64 on the others)", "" })
        .positionals(1, 1, "example");
    std::string why;
    const std::string hv = p.parse(args, &why) && !p.helpRequested() ? p.value("hypervisor") : std::string();
    const std::string guest = p.isSet("guest") ? p.value("guest") : "debian";
    const auto x = std::find_if(std::begin(kVmExamples), std::end(kVmExamples),
                                [&](const VmExample& e)
                                {
                                    return hv == e.hypervisor;
                                });
    const std::string arch = p.isSet("arch") ? p.value("arch") : x == std::end(kVmExamples) ? "" : x->arch;

    if (x == std::end(kVmExamples) || (guest != "debian" && guest != "windows") ||
        (arch != "arm64" && arch != "amd64") || p.positional().empty() || p.positional()[0] != "example" ||
        !p.isSet("dir"))
    {
        std::cerr
            << "usage: updraftctl fleet vm example --hypervisor fusion|utm|libvirt|hyperv|tart|virtualbox|proxmox|qemu --dir DIR [--guest debian|windows] [--arch arm64|amd64]\n";
        return kUsage;
    }

    const bool windows = guest == "windows";
    const ProfilesFile::Example e = ProfilesFile::example(guest, arch, x->guestTools);
    Json vm;
    vm.set("op", "create")
        .set("name", "lab01")
        .set("hypervisor", hv)
        .set("mac", x->mac)
        .set("network", "lab")
        .set("boot", x->boot)
        .set("start", true);

    if (hv == "tart")
    {
        return tartExample(std::move(vm), p.value("dir"));
    }

    vm.set("spec", Json()
                       .set("arch", arch)
                       .set("cpus", windows ? 4 : 2)
                       .set("memory_mib", windows ? 4096 : 2048)
                       .set("disk_gib", windows ? 64 : 20)
                       .set("guest", guest));
    Json list = Json::Array{};
    list.push(std::move(vm));

    updraft::fleet::Vms checked;
    if (!updraft::fleet::Vms::read(list, &checked, &why))
    {
        std::cerr << "updraftctl fleet vm: " << why << "\n";
        return kUsage;
    }

    const std::string dir = p.value("dir");

    if (const int rc = writeNew(dir,
    {
        { "vms.json", Json().set("vms", std::move(list)).dump(2) + "\n" },
        { "profiles.json", profilesFor(e.profiles, x->mac) },
        { e.configName, e.config }
    });
        rc != kOk)
    {
        return rc;
    }

    std::cout
        << "wrote " << dir << "/vms.json, profiles.json and " << e.configName << " (lab01, " << x->mac
        << ", on the owner's network \"lab\")\n"
        << (windows
                ? "next: copy WinPE's files out of the ISO (updraftctl fleet netboot windows-files), fetch them, the drivers, the\n"
                  "      tools .zip and ipxe-" +
                      arch + ".efi to the VM host, set the lab password, put their SHA-256s in, then\n"
                : "next: fetch the " + arch + " kernel and initrd and ipxe-" + arch +
                      ".efi to the VM host, put their SHA-256s in, then\n")
        << "      updraftctl fleet push ... --action netboot --profiles " << dir
        << "/profiles.json --machine VM_HOST_ID\n"
        << "      updraftctl fleet push ... --action vm --vms " << dir << "/vms.json --machine VM_HOST_ID\n";
    return kOk;
}

const char* const kUsageText =
    "usage: updraftctl fleet login --server URL (--user NAME | --sso) | logout --server URL | whoami --server URL   (then --token-file is not needed)\n"
    "       updraftctl fleet init (--policy-repo O/R | --source URL) --product NAME[=O/R] ... [--server URL] [-o agent.json]   (a config for a new machine)\n"
    "       updraftctl fleet doctor MACHINE --server URL                    (why a machine does not answer)\n"
    "       updraftctl fleet status --server URL --token-file FILE [--product P] [--channel C] [--stale-days N] [--max-failure-rate R] [--json]\n"
    "       updraftctl fleet machines|compliance --server URL --token-file FILE [--json | --csv] [--fail-on-noncompliant]\n"
    "       updraftctl fleet machines ... (--where CONDITION | --tag TAG ...)   (those it holds for, e.g. 'disk.free < 10 GB')\n"
    "       updraftctl fleet tag ... (--machine ID ... | --where CONDITION | --tag TAG ...) [--add TAG ...] [--remove TAG ...]\n"
    "       updraftctl fleet note ... --machine ID --text TEXT\n"
    "       updraftctl fleet category|smart-group ...                       (what machines are sorted by; see category --help)\n"
    "       updraftctl fleet help [--take N | --close N]                    (who asked for help at a machine; see help --help)\n"
    "       updraftctl fleet access-keys [--make NAME | --end ID]           (for AI clients at /mcp; see access-keys --help)\n"
    "       updraftctl fleet automation [stop|resume]                       (commands the server approves without a person)\n"
    "       updraftctl fleet assign|requests ...                            (software for machines, and who asked for some; see assign --help)\n"
    "       updraftctl fleet rules check FILE [--json] | reference | put FILE --server URL --token-file FILE | from-osv PATH ...   (compliance rules)\n"
    "       updraftctl fleet push --server URL --token-file FILE --key FILE --action install|rollback|uninstall|check-now|pause|resume [--product P --version V]\n"
    "                             (--all | --group G ... | --machine ID ... | --tag TAG ... | --where CONDITION) [--valid-for MIN] [--override-window] [--accept-license NAME] [--dry-run]\n"
    "       updraftctl fleet push ... --action run-script --script FILE [--interpreter NAME] [--arg A ...] [--timeout-min N] [--check NAME:KIND:VALUE ...]\n"
    "                             (only the machines and whoever approves can read it; --leave-out: without machines nobody vouched for)\n"
    "       updraftctl fleet push ... --action run-script ... (--at TIME [--on DAYS] | --every MIN | --when \"every other Friday at 09:00\" [--from DATE]) --until DATE   (by itself)\n"
    "       updraftctl fleet schedules [--ended] [--json]                   (every script that runs by itself)\n"
    "       updraftctl fleet push ... --wait [--timeout T] [--format text|csv|json] [--group-output]   (then the combined results of every machine)\n"
    "       updraftctl fleet results --server URL --token-file FILE COMMAND... [--wait] ...   (the same for an earlier push; see results --help)\n"
    "       updraftctl fleet scripts languages                              (the script languages, how each is recognised and run)\n"
    "       updraftctl fleet push ... --action fetch --url URL [--name FILE] (--sha256 HEX --size BYTES | --from-file LOCAL_COPY)\n"
    "       updraftctl fleet push ... --action netboot --profiles FILE      (the boot server's profiles; {\"profiles\": []} clears them)\n"
    "       updraftctl fleet push ... --action packages (--install NAME[=VERSION] ... | --remove NAME ... | --update NAME ...\n"
    "                                 | --upgrade | --system-update | --force-update KB ... | (--hold-update KB ... | --hold-updates) --until DAY\n"
    "                                 | --release-update KB ... | --release-updates | --refresh)\n"
    "       updraftctl fleet push ... --action vm --vms FILE                 (create, start, stop, suspend, resume or delete VMs on a VM host)\n"
    "       updraftctl fleet push ... --action vm --op start|stop|suspend|resume|delete --vm NAME ...   (VMs the agent made)\n"
    "       updraftctl fleet push ... --action vm --op copy --vm NAME --as NEW ... --hypervisor NAME --network NAME [--no-start]\n"
    "       updraftctl fleet push ... --action vm --op snapshot|revert|delete-snapshot --vm NAME ... --snapshot NAME [--confirm NAME]\n"
    "                             (revert loses everything in the VM since the snapshot, and asks first)\n"
    "       updraftctl fleet push ... --snapshot-first NAME --snapshot-vm VM ... [--vm-host ID]   (a snapshot before any push that changes something)\n"
    "       updraftctl fleet push ... --action job --op stop|pause|resume --job COMMAND_ID   (the work an earlier command started)\n"
    "       updraftctl fleet push ... --two-people                             (leave it waiting for a second person's approval)\n"
    "       updraftctl fleet trust [ROOT.pem] [--server URL]                  (the root certificate this computer goes by, and who may do what)\n"
    "       updraftctl fleet pending --server URL --token-file FILE [--json]\n"
    "       updraftctl fleet approve ID --server URL --token-file FILE --key FILE [--yes]   (shows all of it, then approves the same bytes)\n"
    "       updraftctl fleet deny ID --server URL --token-file FILE [--yes]\n"
    "       updraftctl fleet drafts [show|approve|deny ID]                     (commands an AI client proposed; see updraftctl fleet drafts --help)\n"
    "       updraftctl fleet push ... --action macro --macro FILE                     (play mouse and keyboard steps; the person there is asked)\n"
    "       updraftctl fleet macro check FILE                               (is this macro valid? nothing is sent)\n"
    "       updraftctl fleet netboot example --kind debian|ubuntu|rhel|windows|proxmox --dir DIR [--arch amd64|arm64] [--hypervisor vmware|qemu]\n"
    "       updraftctl fleet netboot windows-files ISO-OR-FOLDER --dir DIR [--name PREFIX]   (WinPE's files for a windows profile)\n"
    "       updraftctl fleet vm example --hypervisor fusion|utm|libvirt|hyperv|tart|virtualbox|proxmox|qemu --dir DIR [--guest debian|windows]\n"
    "       updraftctl fleet rollout create|edit|list|show|advance|recall|delete ...   (staged rings; see updraftctl fleet rollout --help)\n"
    "       updraftctl fleet output --server URL --token-file FILE (--command ID | --log ID) --machine ID [--follow] [--key FILE]\n"
    "       updraftctl fleet push ... --action run-script --script FILE --name NAME --at 03:00 [--on mon,fri] --until 2027-01-31   (or --every MINUTES)\n"
    "       updraftctl fleet runs --server URL --token-file FILE --command ID [--machine ID] [--json]   (how such a script went)\n"
    "       updraftctl fleet push ... --action message --title TEXT --text TEXT [--urgent]   (for the people at the machines)\n"
    "       updraftctl fleet push ... --action local-account --op lock|unlock|admin|no-admin --account NAME [--for MINUTES|good]   (admin: make it an administrator, for that long; over 7 days needs the right unlimited-time)\n"
    "       updraftctl fleet push ... --action collect --entry NAME ...      (files the machine's owner listed under that name)\n"
    "       updraftctl fleet push ... --action collect --vm NAME ...         (a picture of what that VM's screen shows)\n"
    "       updraftctl fleet files --server URL --token-file FILE --command ID --machine ID --key FILE --out FILE.tar   (what collect sent back)\n"
    "       updraftctl fleet installs --server URL --token-file FILE --machine ID [--json]\n"
    "       updraftctl fleet audit --server URL --token-file FILE [--after N] [--limit M] [--json]     (the server's own record of admin actions)\n";

CommandLine options()
{
    CommandLine p("updraftctl fleet", "The fleet server's admin API");
    p.add({ "server", "url", "Fleet server base URL (updraftfleetd)", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
        .add({ "product", "name", "Only this product (push: the product to install or roll back)", "" })
        .add({ "channel", "name", "Only machines on this channel", "" })
        .add({ "stale-days", "n", "List machines not seen for this many days (default 7)", "" })
        .add(
        {
            "max-failure-rate", "rate", "Warn when the newest version fails more often than this (default 0.05)", ""
        })
        .add({ "json", "", "Print the server's JSON", "" })
        .add({ "csv", "", "machines, compliance: print CSV", "" })
        .add({ "fail-on-noncompliant", "", "compliance: exit 1 when any machine fails a rule", "" })
        .add(
            {
                "action", "name",
                "push: install, rollback, uninstall, check-now, pause, resume, run-script, fetch, netboot, packages, vm, job, macro, restart, collect, wake, message or local-account",
                ""
            })
        .add({ "version", "x.y.z", "push install: version to install", "" })
        .add({ "all", "", "push: every machine", "" })
        .add({ "group", "group", "push: machines in this host group (repeatable)", "", {}, true })
        .add({ "machine", "id", "push: this machine id (repeatable)", "", {}, true })
        .add(
        {
            "tag",
            "tag",
            "machines, push: the machines that have this tag now (repeatable: any of them)",
            "",
            {},
            true
        })
        .add(
        {
            "where", "condition",
            "machines, push: the machines this condition holds for, in the rule language: disk.free < 10 GB", ""
        })
        .add(
            {
                "key", "file",
                "push: Ed25519 secret key file (or UPDRAFT_APPROVAL_KEY, or the saved one: updraftctl key); output: a key that approved the script",
                ""
            })
        .add({ "valid-for", "minutes", "push: minutes the command stays valid (default 1440; 15 for a macro)", "" })
        .add({ "override-window", "", "push install: ignore the maintenance window", "" })
        .add(
        {
            "accept-license", "name", "push install: the licence of a vendor installer you accept for these machines",
            ""
        })
        .add({ "dry-run", "", "push: print the approved command instead of sending it", "" })
        .add({ "script", "file", "push run-script: the script to run (at most 48 KiB)", "" })
        .add({ "interpreter", "name", ScriptOption::interpreterHelp("push run-script: "), "" })
        .add({ "arg", "value", "push run-script: an argument for the script (repeatable)", "", {}, true })
        .add(
        {
            "timeout-min", "minutes", "push run-script: stop the script after this long (default 30, at most 240)", ""
        })
        .add(
        {
            "check",
            "name:kind:value",
            "push run-script: exit-code, output-contains, file-exists or program (repeatable)",
            "",
            {},
            true
        })
        .add(
        {
            "leave-out", "",
            "push run-script: send it without the machines that can't be sent one (nobody vouched for their keys)", ""
        })
        .add({ "url", "url", "push fetch: where the file is (https, or http to the machine itself)", "" })
        .add({ "entry", "name", "push collect: a name in the machine's collect.entries (repeatable)", "", {}, true })
        .add({ "out", "file", "files: where to save the archive (.tar)", "" })
        .add(
            {
                "name", "name",
                "push fetch: the file name in the machine's downloads folder (default: from the URL); push run-script with --at or --every: what to call it",
                ""
            })
        .add({ "sha256", "hex", "push fetch: the file's SHA-256", "" })
        .add({ "size", "bytes", "push fetch: the file's size", "" })
        .add({ "from-file", "path", "push fetch: a local copy of the file, for its SHA-256 and size", "" })
        .add(
        {
            "profiles", "file",
            "push netboot: the boot profiles (JSON; \"config\": \"@file\" reads an answer file next to it)", ""
        })
        .add({ "vms", "file", "push vm: the virtual machines (JSON, as fleet vm example writes)", "" })
        .add(
        {
            "vm",
            "name",
            "push vm: a VM the agent made, for --op; push collect: the VM whose screen to picture (repeatable)",
            "",
            {},
            true
        })
        .add(
            {
                "op", "name",
                "push job: stop, pause or resume; push vm: copy, start, stop, suspend, resume, delete, snapshot, revert or delete-snapshot; push local-account: lock, unlock, admin or no-admin",
                ""
            })
        .add({ "account", "name", "push local-account: the account on the machines", "" })
        .add({ "for", "minutes", "push local-account --op admin: for how long, in minutes, or good", "" })
        .add({ "as", "name", "push vm --op copy: the name of a copy (repeatable)", "", {}, true })
        .add({ "hypervisor", "name", "push vm --op copy: the one the VM is on", "" })
        .add({ "network", "name", "push vm --op copy: a network the host's owner named (vms.networks)", "" })
        .add({ "no-start", "", "push vm --op copy: leave the copies off", "" })
        .add(
        {
            "snapshot", "name", "push vm: the snapshot's exact name, for --op snapshot, revert or delete-snapshot", ""
        })
        .add(
        {
            "confirm",
            "name",
            "push vm: yes to losing what a revert to, or deleting, this snapshot loses (repeatable)",
            "",
            {},
            true
        })
        .add({ "snapshot-first", "name", "push: take this snapshot first, and push only once it is taken", "" })
        .add({ "snapshot-vm", "name", "push: the VM to snapshot first (repeatable)", "", {}, true })
        .add(
        {
            "vm-host", "id", "push: the machine that runs the VM to snapshot first (default: the one --machine)", ""
        })
        .add({ "job", "id", "push job: the id of the command whose work it stops, pauses or resumes", "" })
        .add(
            {
                "mac",
                "address",
                "push wake: a hardware address the machine sends wake packets to (repeatable); fleet wake finds it for you",
                "",
                {},
                true
            })
        .add({ "macro", "file", "push macro: the macro to play (JSON)", "" })
        .add({ "command", "id", "output, runs: the command id push printed", "" })
        .add({ "follow", "", "output: keep printing until the script or install ends", "" })
        .add({ "log", "id", "output: an install log id from fleet installs", "" })
        .add(
        {
            "after", "n",
            "audit: entries after this number, all of them unless --limit is given (default: the newest 100)", ""
        })
        .add({ "limit", "n", "audit: at most this many entries (1 to 500)", "" })
        .add({ "two-people", "", "push: leave the command waiting until a second person has approved it", "" })
        .add({ "yes", "", "approve, deny: do not ask", "" })
        .positionals(1, 2, "status|machines|compliance|push|pending|cosign|decline|output|runs|installs|audit");
    TimesOption::add(&p);
    MessageOption::add(&p);
    TrustOption::add(&p);
    PackagesOption::add(&p, "push packages: ");
    ResultsCommand::addOptions(&p, "push: ");
    return p;
}

} // namespace

std::string FleetCommand::tokenFor(const std::string& server, const std::string& file)
{
    if (!file.empty())
    {
        return TokenFile::text(file);
    }

    const char* env = std::getenv("UPDRAFT_FLEET_TOKEN");
    return env && *env ? env : LoginCommand::savedToken(server);
}

std::optional<Json> FleetCommand::summary(const std::string& server, const std::string& token,
                                          const std::string& product, const std::string& channel, int staleDays,
                                          std::string* error)
{
    std::map<std::string, std::string> q
    {
        {
            "stale_days",
            std::to_string(staleDays)
        }
    };

    if (!product.empty())
    {
        q["product"] = product;
    }

    if (!channel.empty())
    {
        q["channel"] = channel;
    }

    return Admin(server, token).call("GET", "/admin/fleet", {}, error, q);
}

// An older server ignores the condition and answers with every machine, so an answer that does not repeat it is refused.
std::optional<Json> FleetCommand::find(const std::string& server, const std::string& token, const std::string& where,
                                       std::string* error)
{
    auto r = Admin(server, token).call("GET", "/admin/machines", {}, error, { { "where", where } });
    if (!r || (*r)["where"].asString() == ServerText::clean(Json(where)).asString())
    {
        return r;
    }

    *error = "this fleet server is too old to find machines by a condition or a tag";
    return std::nullopt;
}

std::map<std::string, std::string> FleetCommand::queryOf(const std::string& path)
{
    const std::size_t q = path.find('?');
    std::map<std::string, std::string> query;

    for (const std::string& part :
         q == std::string::npos ? std::vector<std::string>() : Text::split(path.substr(q + 1), '&'))
    {
        const std::size_t eq = part.find('=');
        query[part.substr(0, eq)] =
            eq == std::string::npos ? std::string() : updraft::base::Url::percentDecode(part.substr(eq + 1));
    }

    return query;
}

std::optional<Json> FleetCommand::call(const std::string& server, const std::string& token, const std::string& method,
                                       const std::string& path, const std::string& body, std::string* error,
                                       bool* refused)
{
    const Admin admin(server, token);
    auto out = admin.call(method, path.substr(0, path.find('?')), body, error, queryOf(path));

    if (refused)
    {
        *refused = !out && admin.answered;
    }

    return out;
}

std::optional<Json> FleetCommand::callRaw(const std::string& server, const std::string& token,
                                          const std::string& method, const std::string& path, const std::string& body,
                                          std::string* error)
{
    return Admin(server, token).call(method, path.substr(0, path.find('?')), body, error, queryOf(path), true);
}

std::string FleetCommand::newestVersionLine(const Json& product, double maxRate, bool* above)
{
    const Json& n = product["newest"];
    *above = false;

    if (n.object().empty())
    {
        return {};
    }

    const double rate = n["failure_rate"].asNumber();
    *above = rate > maxRate;
    char pct[32];
    std::snprintf(pct, sizeof pct, rate * 100 < 10 ? "%.1f" : "%.0f", rate * 100);
    return "newest " + n["version"].asString() + ": " + num(n["attempts"]) + " attempt(s), " + num(n["failed"]) +
           " failed (" + pct + "%)";
}

std::optional<std::vector<std::string>> FleetCommand::machineIds(const std::string& server, const std::string& token,
                                                                 const std::vector<std::string>& given,
                                                                 std::string* error)
{
    const auto whole = [](const std::string& id)
    {
        return id.size() == 32 && id.find_first_not_of("0123456789abcdef") == std::string::npos;
    };

    if (std::all_of(given.begin(), given.end(), whole))
    {
        return given;
    }

    const auto r = Admin(server, token).call("GET", "/admin/machines", {}, error);

    if (!r)
    {
        return std::nullopt;
    }

    std::vector<std::string> out;

    for (const std::string& g : given)
    {
        if (whole(g))
        {
            out.push_back(g);
            continue;
        }

        std::vector<std::string> found;

        for (const Json& m : (*r)["machines"].array())
        {
            const std::string &id = m["id"].asString(), &label = m["label"].asString();

            if (id == g)
            {
                found = { id };
                break;
            }

            if (label == g || (g.size() >= kShortestId && id.starts_with(g)))
            {
                found.push_back(id);
            }
        }

        if (found.size() != 1)
        {
            *error = found.empty() ? "no machine is \"" + g + "\" (updraftctl fleet machines lists them)"
                                   : "\"" + g + "\" could be " + std::to_string(found.size()) +
                                         " machines: " + Text::join(found, ", ");
            return std::nullopt;
        }

        if (found[0] != g)
        {
            std::cerr << g << " is " << found[0] << "\n";
        }

        out.push_back(found[0]);
    }

    return out;
}

bool FleetCommand::completeIds(CommandLine* p, const std::vector<std::string>& options, std::string* error)
{
    const std::string server = p->value("server");
    for (const std::string& name : options)
    {
        if (!p->isSet(name))
        {
            continue;
        }

        const auto ids = machineIds(server, tokenFor(server, p->value("token-file")), p->values(name), error);

        if (!ids)
        {
            return false;
        }

        p->set(name, *ids);
    }

    return true;
}

int FleetCommand::run(const std::vector<std::string>& args)
{
    if (!args.empty() && LoginCommand::owns(args[0]))
    {
        return LoginCommand::run(args);
    }

    if (!args.empty() && CareCommand::owns(args[0]))
    {
        return CareCommand::run(args);
    }

    if (!args.empty() && SortingCommand::owns(args[0]))
    {
        return SortingCommand::run(args);
    }

    if (!args.empty() && AssignCommand::owns(args[0]))
    {
        return AssignCommand::run(args);
    }

    if (!args.empty() && MachinesCommand::owns(args[0]))
    {
        return MachinesCommand::run(args);
    }

    if (!args.empty() && args[0] == "trust")
    {
        return CertCommand::trust({ args.begin() + 1, args.end() }, { std::cout, std::cerr });
    }

    if (!args.empty() && args[0] == "init")
    {
        return EnrolCommand::run({ args.begin() + 1, args.end() });
    }

    if (!args.empty() && args[0] == "doctor")
    {
        return DoctorCommand::run({ args.begin() + 1, args.end() });
    }

    if (!args.empty() && args[0] == "help")
    {
        return HelpCommand::run({ args.begin() + 1, args.end() });
    }

    if (!args.empty() && args[0] == "access-keys")
    {
        return AccessKeysCommand::run({ args.begin() + 1, args.end() });
    }

    if (!args.empty() && args[0] == "automation")
    {
        return AutomationCommand::run({ args.begin() + 1, args.end() });
    }

    if (!args.empty() && args[0] == "drafts")
    {
        return DraftsCommand::run({ args.begin() + 1, args.end() });
    }

    if (!args.empty() && args[0] == "alerts")
    {
        return AlertsCommand::run({ args.begin() + 1, args.end() });
    }

    if (!args.empty() && args[0] == "changes")
    {
        return ChangesCommand::run({ args.begin() + 1, args.end() });
    }

    if (!args.empty() && args[0] == "schedules")
    {
        return SchedulesCommand::run({ args.begin() + 1, args.end() });
    }

    if (!args.empty() && args[0] == "wake")
    {
        return WakeCommand::run({ args.begin() + 1, args.end() });
    }

    if (!args.empty() && args[0] == "rules")
    {
        return RulesCommand::run(std::vector<std::string>(args.begin() + 1, args.end()));
    }

    if (!args.empty() && args[0] == "netboot")
    {
        return netboot(std::vector<std::string>(args.begin() + 1, args.end()));
    }

    if (!args.empty() && args[0] == "vm")
    {
        return vm(std::vector<std::string>(args.begin() + 1, args.end()));
    }

    if (!args.empty() && args[0] == "rollout")
    {
        return RolloutCommand::run(std::vector<std::string>(args.begin() + 1, args.end()));
    }

    if (!args.empty() && args[0] == "macro")
    {
        return macro(std::vector<std::string>(args.begin() + 1, args.end()));
    }

    if (!args.empty() && args[0] == "results")
    {
        return ResultsCommand::run(std::vector<std::string>(args.begin() + 1, args.end()));
    }

    if (args == std::vector<std::string>{ "scripts", "languages" })
    {
        return ScriptOption::languages();
    }

    CommandLine p = options();
    std::string why;

    if (!p.parse(args, &why))
    {
        std::cerr << "error: " << why << "\n" << kUsageText;
        return kUsage;
    }

    if (p.helpRequested())
    {
        std::cout << kUsageText << "\n" << p.helpText();
        return kOk;
    }

    using Handler = int (Verbs::*)() const;

    static const std::map<std::string, Handler> kVerbs
    {
        {
            "status",
            &Verbs::status
        },
        {
            "machines",
            &Verbs::machines
        },
        {
            "compliance",
            &Verbs::compliance
        },
        {
            "push",
            &Verbs::push
        },
        {
            "output",
            &Verbs::output
        },
        {
            "runs",
            &Verbs::runs
        },
        {
            "files",
            &Verbs::files
        },
        {
            "installs",
            &Verbs::installs
        },
        {
            "audit",
            &Verbs::audit
        },
        {
            "pending",
            &Verbs::pending
        },
        {
            "approve",
            &Verbs::approve
        },
        {
            "deny",
            &Verbs::deny
        }
    };

    const auto verb = kVerbs.find(p.positional()[0]);

    const bool takesId = p.positional()[0] == "approve" || p.positional()[0] == "deny";
    if (p.positional().size() > 1 && !takesId)
    {
        std::cerr << kUsageText;
        return kUsage;
    }

    FleetProfile::fill(&p);

    if (verb == kVerbs.end() || !p.isSet("server"))
    {
        std::cerr << kUsageText;
        return kUsage;
    }

    const bool push = p.positional()[0] == "push";
    for (const char* option : { "machine", "vm-host" })
    {
        const auto typed = p.values(option);

        if (!completeIds(&p, { option }, &why))
        {
            return fail(why);
        }

        if (push && !NamedMachines::meant(p, typed, p.values(option)))
        {
            return fail("not approved");
        }
    }

    const Verbs verbs(p);
    return (verbs.*verb->second)();
}
