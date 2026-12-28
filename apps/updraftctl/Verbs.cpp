#include "Verbs.h"

#include "Admin.h"
#include "BundleCommand.h"
#include "Confirmation.h"
#include "FleetCommand.h"
#include "MessageOption.h"
#include "NamedMachines.h"
#include "PackagesOption.h"
#include "Question.h"
#include "ResultsCommand.h"
#include "ScriptOption.h"
#include "SealedCommand.h"
#include "SecondApproval.h"
#include "SnapshotFirst.h"
#include "TimesOption.h"
#include "TrustOption.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/AuditPage.h"
#include "updraft/fleet/AuditQuery.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/fleet/ProfilesFile.h"
#include "updraft/fleet/Removed.h"
#include "updraft/fleet/VmsFile.h"
#include "updraft/fleet_client/ServerText.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/results/FleetCsv.h"
#include "WindowsFiles.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iosfwd>
#include <iostream>
#include <map>
#include <thread>
#include <utility>

int Verbs::macro(const std::vector<std::string>& args)
{
    if (args.size() != 2 || args[0] != "check")
    {
        std::cerr << "usage: updraftctl fleet macro check FILE\n";
        return kUsage;
    }

    updraft::fleet::Macro macro;

    if (!Verbs::readMacro(args[1], &macro))
    {
        return kFail;
    }

    char seconds[32];

    std::snprintf(seconds, sizeof seconds, "%.1f", double(macro.durationMs()) / 1000);
    std::cout << "\"" << macro.name << "\" OK: " << macro.steps.size() << " step(s), " << seconds << " s"
              << (macro.repeat > 1 ? " in " + std::to_string(macro.repeat) + " passes" : std::string()) << "\n";
    return kOk;
}

int Verbs::writeNew(const std::string& dir, const std::vector<std::pair<std::string, std::string>>& files)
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

int Verbs::netboot(const std::vector<std::string>& args)
{
    using updraft::fleet::ProfilesFile;

    if (!args.empty() && args[0] == "windows-files")
    {
        return WindowsFiles::run(std::vector<std::string>(args.begin() + 1, args.end()));
    }

    updraft::base::CommandLine line("updraftctl fleet netboot", "Boot profiles for the boot server role");

    line.add({ "kind", "kind", "debian, ubuntu, rhel, windows or proxmox", "" })
        .add({ "dir", "folder", "where to write profiles.json and the answer file", "" })
        .add({ "arch", "arch", "amd64 (default) or arm64", "" })
        .add({ "hypervisor", "name", "vmware or qemu: the guest tools to install (default none)", "" })
        .positionals(1, 1, "example");

    std::string why;
    const bool parsed = line.parse(args, &why) && !line.helpRequested();
    const ProfilesFile::Example example =
        ProfilesFile::example(line.value("kind"), line.isSet("arch") ? line.value("arch") : "amd64",
                              line.isSet("hypervisor") ? line.value("hypervisor") : "none");

    if (!parsed || line.positional()[0] != "example" || example.profiles.empty() || !line.isSet("dir"))
    {
        std::cerr
            << "usage: updraftctl fleet netboot example --kind debian|ubuntu|rhel|windows|proxmox --dir DIR [--arch amd64|arm64] [--hypervisor vmware|qemu]\n"
               "       updraftctl fleet netboot windows-files ISO-OR-FOLDER --dir DIR [--name PREFIX]\n";
        return kUsage;
    }

    const std::string dir = line.value("dir");

    if (const int rc = writeNew(dir, { { "profiles.json", example.profiles }, { example.configName, example.config } });
        rc != kOk)
    {
        return rc;
    }

    std::cout << "wrote " << dir << "/profiles.json and " << dir << "/" << example.configName << "\n";

    if (line.value("kind") == "windows")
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
              << (line.value("kind") == "ubuntu" ? " and the ISO" : "")
              << " to the boot server (push --action fetch), put their SHA-256s in, then\n"
              << "      updraftctl fleet push ... --action netboot --profiles " << dir
              << "/profiles.json --machine BOOT_SERVER_ID\n";
    return kOk;
}

int Verbs::machines() const
{
    std::string why;

    if (m_p.isSet("where") && m_p.isSet("tag"))
    {
        std::cerr << "error: give --where or --tag, not both\n";
        return kUsage;
    }

    const std::string where = condition();
    const bool search = m_p.isSet("where") || !where.empty();
    const auto currentFound = search ? found(where, &why) : m_admin.call("GET", "/admin/machines", {}, &why);

    if (!currentFound)
    {
        return fail(why);
    }

    if (m_p.isSet("json"))
    {
        printJson(*currentFound);
        return kOk;
    }

    const auto& ms = (*currentFound)["machines"].array();

    if (search)
    {
        std::cerr << summary(*currentFound) << "\n";
    }

    if (m_p.isSet("csv"))
    {
        std::cout << updraft::results::FleetCsv::machines((*currentFound)["machines"]);
        return kOk;
    }

    if (ms.empty())
    {
        std::cout << "no machines yet\n";
    }

    for (const updraft::base::Json& m : ms)
    {
        const updraft::base::Json& compliance = m["compliance"];
        std::vector<std::string> products;

        for (const updraft::base::Json& pv : m["products"].array())
        {
            products.push_back(pv["product"].asString() + ' ' + pv["installed"].asString());
        }

        const std::string& label = m["label"].asString();

        std::cout << m["id"].asString() << "  " << padded(m["presence"].asString(), 8) << "  "
                  << (label.empty() ? "-" : label) << "  [" << updraft::base::Text::join(products, ", ") << "]  pass "
                  << num(compliance["pass"]) << " fail " << num(compliance["fail"]) << " unknown "
                  << num(compliance["unknown"]) << tagsOf(m) << "\n";
    }

    return kOk;
}

int Verbs::compliance() const
{
    std::string why;
    const auto answer = m_admin.call("GET", "/admin/compliance", {}, &why);

    if (!answer)
    {
        return fail(why);
    }

    if (m_p.isSet("json"))
    {
        printJson(*answer);
        return kOk;
    }

    const auto& rules = (*answer)["rules"].array();

    if (m_p.isSet("csv"))
    {
        return complianceCsv((*answer)["rules"]);
    }

    if (rules.empty())
    {
        std::cout << "no compliance rules (PUT /admin/rules, or add one in the console)\n";
        return kOk;
    }

    bool anyFail = false;

    for (const updraft::base::Json& o : rules)
    {
        std::cout << o["id"].asString() << ": pass " << num(o["pass"]) << ", fail " << num(o["fail"]) << ", unknown "
                  << num(o["unknown"]) << (o["excepted"].asInt() ? ", excepted " + num(o["excepted"]) : std::string())
                  << "   " << o["title"].asString() << "\n";

        for (const updraft::base::Json& f : o["failing"].array())
        {
            std::cout << "    " << f["machine"].asString() << "  " << f["evidence"].asString() << "\n";
            anyFail = true;
        }

        for (const updraft::base::Json& f : o["excepted_machines"].array())
        {
            std::cout << "    " << f["machine"].asString() << "  excepted until " << f["until"].asString() << ": "
                      << f["reason"].asString() << "\n";
        }
    }

    return m_p.isSet("fail-on-noncompliant") && anyFail ? kFail : kOk; // for scripts and CI
}

int Verbs::complianceCsv(const updraft::base::Json& rules) const
{
    std::cout << updraft::results::FleetCsv::compliance(rules);

    const auto matches = [](const updraft::base::Json& r)
    {
        return r["fail"].asInt() > 0;
    };

    const bool anyFail = std::any_of(rules.array().begin(), rules.array().end(), matches);

    return m_p.isSet("fail-on-noncompliant") && anyFail ? kFail : kOk;
}

int Verbs::runs() const
{
    std::string why;
    std::string query = m_p.isSet("machine") ? m_p.values("machine").front() : std::string();
    const auto answer = m_admin.call("GET", "/admin/commands/" + m_p.value("command") + "/runs", {}, &why,
                                     query.empty() ? std::map<std::string, std::string>()
                                                   : std::map<std::string, std::string>{ { "machine", query } });

    if (!answer)
    {
        return fail(why);
    }

    if (m_p.isSet("json"))
    {
        std::cout << answer->dump() << "\n";
        return kOk;
    }

    std::cout << (*answer)["name"].asString() << "\n";

    if ((*answer)["runs"].size() == 0)
    {
        std::cout << "it has not run yet\n";
    }

    for (const updraft::base::Json& x : (*answer)["runs"].array())
    {
        std::cout << x["received"].asString() << "  " << x["machine"].asString() << "  " << x["outcome"].asString()
                  << (x["code"].asString().empty() ? "" : " (" + x["code"].asString() + ")") << "  "
                  << x["command"].asString() << "\n";
    }

    return kOk;
}

int Verbs::push() const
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

    PushContent content;
    content.action = *action;

    if (!readContent(&content))
    {
        return kUsage;
    }

    if (const int rc = readTarget(&content.target); rc != kOk)
    {
        return rc;
    }

    const bool guarded = SnapshotFirst::wanted(m_p);
    PushWay way;
    way.first = guarded ? SnapshotFirst::from(m_p, *action) : std::nullopt;

    if ((guarded && !way.first) || !Confirmation::given(content.vms, m_p.values("confirm")))
    {
        return kUsage;
    }

    if (const int rc = readApproval(content, &way); rc != kOk)
    {
        return rc;
    }

    return buildAndSend(content, &way);
}

bool Verbs::readContent(PushContent* content) const
{
    if (content->action == updraft::fleet::CommandAction::RunScript && !readScript(&content->script))
    {
        return false;
    }

    if (!readTimes(content) || !readPart(content))
    {
        return false;
    }

    content->wake.macs = m_p.values("mac");
    return true;
}

bool Verbs::readTimes(PushContent* content) const
{
    using updraft::fleet::TaskSchedule;

    if (!TimesOption::wanted(m_p))
    {
        return true;
    }

    std::string bad;

    content->times = content->action == updraft::fleet::CommandAction::RunScript
                         ? TimesOption::read(m_p, updraft::base::Time::now(), &bad)
                         : std::nullopt;

    if (!content->times)
    {
        std::cerr << "error: " << (bad.empty() ? "only a script can run at times of its own" : bad) << "\n";
        return false;
    }

    if (content->times->kind == TaskSchedule::Kind::Rule)
    {
        std::cerr << "next runs, by each machine's own clock:\n"
                  << TimesOption::nextRuns(*content->times, updraft::base::Time::now(), 6);
    }

    return true;
}

bool Verbs::readPart(PushContent* content) const
{
    using updraft::fleet::CommandAction;

    std::string bad;
    switch (content->action)
    {
    case CommandAction::Message:
        if (!MessageOption::read(m_p, &content->message, &bad))
        {
            std::cerr << "error: " << bad << "\n";
            return false;
        }

        return true;
    case CommandAction::LocalAccount:
        return readAccount(&content->account);
    case CommandAction::Fetch:
        return readFetch(&content->fetch);
    case CommandAction::Netboot:
        return readProfiles(&content->netboot);
    case CommandAction::Packages:
        return readPackages(&content->packages);
    case CommandAction::Vm:
        return readVms(&content->vms);
    case CommandAction::Job:
        return readJob(&content->job);
    case CommandAction::Macro:
        return readMacro(m_p.value("macro"), &content->macro);
    case CommandAction::Collect:
        content->collect = { m_p.values("entry"), m_p.values("vm") };

        if (m_p.values("entry").empty() && m_p.values("vm").empty())
        {
            std::cerr
                << "error: collect needs --entry NAME (a name in the machine's collect.entries) or --vm NAME (a picture of its screen)\n";
            return false;
        }

        return true;
    default:
        return true;
    }
}

int Verbs::readApproval(const PushContent& content, PushWay* way) const
{
    way->key = updraft::keys::ApprovalKey::find(m_p.value("key"));

    if (!way->key.ok())
    {
        std::cerr << "error: " << way->key.error << "\n";
        return kUsage;
    }

    std::string why;

    way->needsTwo = m_p.isSet("two-people");
    way->trust = TrustOption::find(m_p, TrustOption::fromServer(m_p.value("server")), &why);

    if (way->trust)
    {
        way->account = TrustOption::accountOf(*way->trust, way->key.key);
        why = pushProblem(content, *way);
    }

    if (!why.empty())
    {
        std::cerr << "error: " << why << "\n";
        return kUsage;
    }

    return kOk;
}

std::string Verbs::pushProblem(const PushContent& content, const PushWay& way)
{
    updraft::fleet::Command lasts;
    lasts.action = content.action;
    lasts.localAccount = content.account;

    if (const std::string why =
            SecondApproval::pushProblem(*way.trust, content.action, way.key.key, way.needsTwo, lasts.unusuallyLong());
        !why.empty() || !way.first)
    {
        return why;
    }

    // the snapshot is waited for here, which a second person's review could make take hours
    if (way.needsTwo)
    {
        return "--snapshot-first can't be used with --two-people: push the snapshot on its own, then this command";
    }

    return SecondApproval::pushProblem(*way.trust, updraft::fleet::CommandAction::Vm, way.key.key, false);
}

int Verbs::minutesOf(const PushContent& content, const PushWay& way) const
{
    using namespace updraft::fleet;

    return m_p.isSet("valid-for")                           ? std::atoi(m_p.value("valid-for").c_str())
           : way.first || Confirmation::needed(content.vms) ? kGuardedMinutes
           : content.action == CommandAction::Macro         ? CommandBuilder::kMacroMinutes
           : content.action == CommandAction::Wake          ? CommandBuilder::kWakeMinutes
                                                            : 24 * 60;
}

updraft::fleet::BuiltCommand Verbs::buildClear(const PushContent& content, int minutes, std::int64_t last) const
{
    using namespace updraft::fleet;
    const auto now = updraft::base::Time::now();
    const CommandTarget& target = content.target;

    if (content.times)
    {
        return CommandBuilder::scheduled(CommandBuilder::buildScript(content.script, target, now, last, minutes),
                                         *content.times);
    }

    switch (content.action)
    {
    case CommandAction::RunScript:
        return CommandBuilder::buildScript(content.script, target, now, last, minutes);
    case CommandAction::Message:
        return CommandBuilder::buildMessage(content.message, target, now, last, minutes);
    case CommandAction::LocalAccount:
        return CommandBuilder::buildAccount(content.account, target, now, last, minutes);
    case CommandAction::Fetch:
        return CommandBuilder::buildFetch(content.fetch, target, now, last, minutes);
    case CommandAction::Netboot:
        return CommandBuilder::buildNetboot(content.netboot, target, now, last, minutes);
    case CommandAction::Packages:
        return CommandBuilder::buildPackages(content.packages, target, now, last, minutes);
    case CommandAction::Vm:
        return CommandBuilder::buildVms(content.vms, target, now, last, minutes);
    case CommandAction::Job:
        return CommandBuilder::buildJob(content.job, target, now, last, minutes);
    case CommandAction::Collect:
        return CommandBuilder::buildCollect(content.collect, target, now, last, minutes);
    case CommandAction::Wake:
        return CommandBuilder::buildWake(content.wake, target, now, last, minutes);
    case CommandAction::Macro:
        return CommandBuilder::buildMacro(content.macro, target, now, last, minutes);
    default:
        return CommandBuilder::build(content.action, m_p.value("product"), m_p.value("version"), target,
                                     m_p.isSet("override-window"), now, last, minutes, m_p.value("accept-license"));
    }
}

updraft::fleet::BuiltCommand Verbs::build(const PushContent& content, const PushWay& way, std::int64_t last) const
{
    auto clear = buildClear(content, way.minutes, last);

    if (clear.command)
    {
        clear.command->account = way.account; // before it is sealed: what is sealed is checked whole
    }

    if (way.needsTwo)
    {
        clear = updraft::fleet::CommandBuilder::byTwoPeople(clear);
    }

    return way.sealed ? way.sealed->seal(std::move(clear), way.key.key, *way.trust, m_p.isSet("leave-out")) : clear;
}

int Verbs::buildAndSend(const PushContent& content, PushWay* way) const
{
    std::string why;
    const auto existing = m_admin.call("GET", "/admin/commands", {}, &why);

    if (!existing)
    {
        return fail(why);
    }

    way->minutes = minutesOf(content, *way);

    if (content.action == updraft::fleet::CommandAction::RunScript)
    {
        way->sealed = SealedCommand::prepare(m_p, { m_p.value("server"), m_p.value("token-file") }, &why);

        if (!way->sealed)
        {
            return fail(why);
        }
    }

    const auto waiting =
        way->needsTwo ? m_admin.call("GET", "/admin/pending", {}, &why) : std::nullopt; // their serials are taken too

    if (way->needsTwo && !waiting)
    {
        return fail(why);
    }

    std::int64_t last = std::max(highestSerial(*existing, way->account),
                                 waiting ? SecondApproval::highestWaitingSerial(*waiting, way->account) : 0);
    auto built = build(content, *way, last);

    if (built.command && way->sealed && !way->sealed->agreed(content.target, m_p.isSet("leave-out")))
    {
        return fail("not approved");
    }

    if (built.command && way->first)
    {
        // the push is known to be good before the snapshot is asked for
        if (const int rc = snapshotFirst(*way->first, way->key.key, way->account, &last); rc != kOk)
        {
            return rc;
        }

        built = build(content, *way, last);
    }

    if (!built.command)
    {
        std::cerr << "error: " << built.error << "\n";
        return kUsage;
    }

    return way->needsTwo ? pushFirst(built, way->key.key) : send(content, *way, *built.command);
}

int Verbs::send(const PushContent& content, const PushWay& way, const updraft::fleet::Command& command) const
{
    const std::string envelope = updraft::fleet::CommandSigner::sign(command, way.key.key);

    if (envelope.empty())
    {
        return fail("could not approve the command with that key");
    }

    if (m_p.isSet("dry-run"))
    {
        std::cout << envelope << "\n";
        return kOk;
    }

    std::string why;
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

    const std::string id = (*sent)["id"].asString();

    if (way.sealed)
    {
        reader->expect(id);
    }

    std::ostream& say = m_p.isSet("wait") ? std::cerr : std::cout; // with --wait, stdout is the results alone

    say << "queued " << id << " (serial " << command.serial << "); machines pick it up at their next report\n";

    if (content.action == updraft::fleet::CommandAction::Job)
    {
        say << "the agent answers under " << id << "; the work's own result shows under " << content.job.command
            << "\n";
    }

    if (way.first)
    {
        return afterPush(*way.first, id, *reader);
    }

    sayNext(content, way.minutes, id, say);
    return m_p.isSet("wait") ? ResultsCommand::afterPush(m_p, id, reader) : kOk;
}

bool Verbs::hasOutput(const PushContent& content)
{
    using updraft::fleet::CommandAction;

    switch (content.action)
    {
    case CommandAction::Message:
    case CommandAction::LocalAccount:
    case CommandAction::CheckNow:
    case CommandAction::Pause:
    case CommandAction::Resume:
    case CommandAction::Job:
    case CommandAction::Wake:
        return false;
    default:
        return !content.times;
    }
}

void Verbs::sayNext(const PushContent& content, int minutes, const std::string& id, std::ostream& say) const
{
    using updraft::fleet::CommandAction;
    const std::string server = updraft::base::Text::shellQuote(m_p.value("server"));

    if (content.times)
    {
        say << "runs " << content.times->describe()
            << ", in each machine's own time; see all: updraftctl fleet schedules; how it went: updraftctl fleet runs --server "
            << server << " --command " << id << "\n";
    }

    if (hasOutput(content))
    {
        say << "follow it: updraftctl fleet output --server " << server << " --command " << id << " --machine "
            << oneMachine(content.target) << " --follow\n";
    }

    if (content.action == CommandAction::Collect)
    {
        say << "then save them: updraftctl fleet files --server " << server << " --command " << id << " --machine "
            << oneMachine(content.target) << (updraft::keys::ApprovalKey::available({}) ? "" : " --key FILE")
            << " --out FILE.tar\n";
    }

    if (content.action == CommandAction::Macro)
    {
        say << "it runs only on machines that report within " << minutes << " minute(s); --valid-for changes that\n";
    }
}

int Verbs::readTarget(updraft::fleet::CommandTarget* target) const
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
    const auto currentFound = found(condition(), &why);

    if (!currentFound)
    {
        return fail(why);
    }

    for (const updraft::base::Json& m : (*currentFound)["machines"].array())
    {
        target->machines.push_back(m["id"].asString());

        if (!m["evidence"].asString().empty())
        {
            std::cerr << "  " << m["id"].asString() << "  "
                      << (m["label"].asString().empty() ? "-" : m["label"].asString()) << "  "
                      << m["evidence"].asString() << "\n";
        }
    }

    std::cerr << summary(*currentFound) << "\n";

    if (target->machines.empty())
    {
        return fail("no machine matches: nothing was approved or sent");
    }

    std::cerr << "The fleet server says that these match:\n";
    NamedMachines::read(m_p, { m_p.value("server"), m_p.value("token-file") }).show(target->machines);
    return Question::yes("Approve it for them?") ? kOk : fail("not approved");
}

std::string Verbs::tagsOf(const updraft::base::Json& m)
{
    std::string out;

    for (const updraft::base::Json& t : m["tags"].array())
    {
        out += " #" + t.asString();
    }

    return out.empty() ? out : " " + out;
}

int Verbs::installs() const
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

    for (const updraft::base::Json& i : (*list)["installs"].array())
    {
        std::cout << i["started"].asString() << "  " << i["product"].asString() << " " << i["version"].asString()
                  << "  " << i["kind"].asString() << "  " << i["state"].asString() << "  " << i["log"].asString()
                  << "\n";
    }

    return kOk;
}

int Verbs::output() const
{
    const std::string id = m_p.value("command");
    const std::string log = m_p.value("log");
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

std::optional<updraft::base::Json> Verbs::outputPage(const std::string& path, const std::string& log,
                                                     const std::string& machine, std::int64_t after,
                                                     std::string* why) const
{
    std::map<std::string, std::string> query
    {
        {
            "after",
            std::to_string(after)
        }
    };

    if (log.empty())
    {
        query["machine"] = machine;
    }

    return m_admin.call("GET", path, {}, why, query);
}

void Verbs::printChunks(const updraft::base::Json& page)
{
    for (const updraft::base::Json& chunk : page["chunks"].array())
    {
        const std::string& stream = chunk["stream"].asString();
        if (stream != "file" && stream != "sealed")
        {
            (stream == "err" ? std::cerr : std::cout) << chunk["data"].asString() << std::flush;
        }
    }
}

int Verbs::finish(const updraft::base::Json& page, const std::string& id, const std::string& log,
                  const std::string& machine, bool gone) const
{
    const std::string note = page["sealed"].asString();
    if (note == "forged" || note == "missing" || note == "server-part")
    {
        return kFail;
    }

    return log.empty() ? result(id, machine, page["truncated"].asBool()) : installResult(machine, log, gone);
}

int Verbs::follow(const std::string& id, const std::string& log, const std::string& machine, int minutes,
                  updraft::sealed_script::PageReader* reader, bool automatic) const
{
    const auto until = std::chrono::steady_clock::now() + std::chrono::minutes(minutes);
    std::string path = log.empty() ? updraft::sealed_script::PageReader::outputPath(id, automatic)
                                   : "/admin/machines/" + machine + "/installs/" + log + "/output";
    std::int64_t after = 0;
    std::string told;
    for (bool looked = false;;)
    {
        std::string why;
        auto page = outputPage(path, log, machine, after, &why);

        if (!page && minutes == kGuardedMinutes && std::chrono::steady_clock::now() < until)
        {
            // one lost answer does not end an hour's wait
            std::this_thread::sleep_for(std::chrono::seconds(3));
            continue;
        }

        if (!page)
        {
            return notKnown(why);
        }

        if (reader && log.empty())
        {
            page = updraft::fleet_client::ServerText::clean(
                reader->read(path + "?machine=" + machine + "&after=" + std::to_string(after), std::move(*page)));
        }

        if (reader && (*page)["sealed"].asString() == "unproven" && !std::exchange(looked, true))
        {
            // clear text: what was signed says how to read it
            path = updraft::sealed_script::PageReader::outputPath(id, approvedByAutomation(id, *reader));
            continue;
        }

        const bool gone = after == 0 && saidRemoved(*page, "the output was ");

        const std::string note = (*page)["sealed"].asString();
        if (!note.empty() && note != std::exchange(told, note))
        {
            std::cerr << "(" << updraft::sealed_script::PageReader::text(note) << ")\n"; // before the text it is about
        }

        printChunks(*page);

        if (gone && (*page)["final"].asBool() && (*page)["removed"]["unfinished"].asInt() > 0)
        {
            return kFail; // it never said how it ended
        }

        after = (*page)["next"].asInt(after);

        if ((*page)["more"].asBool())
        {
            continue;
        }

        if ((*page)["final"].asBool())
        {
            return finish(*page, id, log, machine, gone);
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

int Verbs::files() const
{
    const auto fetch = [this](const std::string& path, std::string* why)
    {
        return FleetCommand::call(m_p.value("server"),
                                  FleetCommand::tokenFor(m_p.value("server"), m_p.value("token-file")), "GET", path, {},
                                  why);
    };

    return BundleCommand::save(m_p, fetch);
}

int Verbs::status() const
{
    const int stale = m_p.isSet("stale-days") ? std::atoi(m_p.value("stale-days").c_str()) : 7;
    const double maxRate = m_p.isSet("max-failure-rate") ? std::atof(m_p.value("max-failure-rate").c_str()) : 0.05;
    std::string why;
    const auto summary =
        FleetCommand::summary(m_p.value("server"), FleetCommand::tokenFor(m_p.value("server"), m_p.value("token-file")),
                              m_p.value("product"), m_p.value("channel"), stale, &why);

    if (!summary)
    {
        return fail(why);
    }

    if (m_p.isSet("json"))
    {
        printJson(*summary);
        return kOk;
    }

    const auto& products = (*summary)["products"].array();

    if (products.empty())
    {
        std::cout << "no reports yet\n";
        return kOk;
    }

    for (const updraft::base::Json& pr : products)
    {
        printProduct(pr, stale, maxRate);
    }

    if (const auto kept = (*summary)["reports_kept_days"].asInt(); kept > 0)
    {
        std::cout << "(reports older than " << updraft::fleet::Removed::days(kept)
                  << " are removed: the counts cover what is kept)\n";
    }

    return kOk;
}

void Verbs::printPage(const updraft::fleet::AuditPage& page) const
{
    if (m_p.isSet("json"))
    {
        printJson(page.toJson());
        return;
    }

    for (const auto& entry : page.entries)
    {
        printEntry(entry);
    }
}

int Verbs::audit() const
{
    using updraft::fleet::AuditPage;
    std::string why;
    std::map<std::string, std::string> query;

    for (const char* name : { "after", "limit" })
    {
        if (m_p.isSet(name))
        {
            query[name] = m_p.value(name);
        }
    }

    if (!updraft::fleet::AuditQuery::parse(m_p.value("after"), m_p.value("limit"), &why))
    {
        std::cerr << "error: --" << why << "\n";
        return kUsage;
    }

    std::cerr << "The server's own record. Whoever runs the server can change it, so it can be wrong or incomplete.\n";

    for (bool first = true;; first = false)
    {
        const auto answer = m_admin.call("GET", "/admin/audit", {}, &why, query);

        if (!answer)
        {
            return fail(why);
        }

        const auto page = AuditPage::fromJson(*answer, &why); // untrusted text: nothing in it may drive the terminal

        if (!page)
        {
            return fail("the server's answer is not a record: " + why);
        }

        if (first)
        {
            auditRange(*page);
        }

        printPage(*page);

        if (!page->more || !m_p.isSet("after") || m_p.isSet("limit"))
        {
            return kOk;
        }

        query["after"] = std::to_string(page->next);
    }
}

int Verbs::snapshotFirst(const SnapshotFirst& s, const std::string& key, const std::string& account,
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

    std::cout << "queued " << id << ": snapshot " << s.name << " of " << updraft::base::Text::join(s.vms, ", ")
              << "; waiting for " << s.host << " (at most " << kGuardedMinutes << " minutes)" << std::endl;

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

int Verbs::afterPush(const SnapshotFirst& s, const std::string& id, updraft::sealed_script::PageReader& reader) const
{
    // a push to groups or everyone is not waited for
    bool failed = false;
    bool open = m_p.values("machine").empty();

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

void Verbs::auditRange(const updraft::fleet::AuditPage& p) const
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

    if (m_p.isSet("after") && updraft::base::Text::toInt64(m_p.value("after"), &after) && p.first > after + 1)
    {
        std::cerr << "(entries " << after + 1 << " to " << p.first - 1 << " are no longer on the server)\n";
    }
}

bool Verbs::saidRemoved(const updraft::base::Json& answer, const char* what)
{
    const auto gone = updraft::fleet::Removed::fromJson(answer["removed"]);

    if (gone)
    {
        std::cerr << "(" << what << gone->text() << ")\n";
    }

    return gone.has_value();
}

SecondApproval Verbs::secondApprover(updraft::Trust trust) const
{
    const auto& words = m_p.positional();

    return SecondApproval(admin(),
    {
        words.size() > 1 ? words[1] : std::string(), m_p.value("key"), std::move(trust), m_p.isSet("yes"),
        m_p.isSet("json")
    });
}

int Verbs::pushFirst(const updraft::fleet::BuiltCommand& built, const std::string& secretKey) const
{
    if (!built.command)
    {
        std::cerr << "error: " << built.error << "\n";
        return kUsage;
    }

    return SecondApproval::pushFirst(admin(), *built.command, secretKey, m_p.isSet("dry-run"));
}

bool Verbs::readFetch(updraft::fleet::Fetch* f) const
{
    f->url = m_p.value("url");

    const auto url = updraft::base::Url::parse(f->url);
    const std::string path = url ? url->path() : std::string();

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

bool Verbs::readProfiles(updraft::fleet::Netboot* n) const
{
    std::string why;

    if (!m_p.isSet("profiles"))
    {
        std::cerr << "error: netboot needs --profiles FILE (updraftctl fleet netboot example --kind debian --dir D)\n";
        return false;
    }

    if (updraft::fleet::ProfilesFile::read(m_p.value("profiles"), n, &why))
    {
        return true;
    }

    std::cerr << "error: --profiles: " << why << "\n";
    return false;
}

bool Verbs::readPackages(updraft::fleet::Packages* p) const
{
    std::string why;

    if (PackagesOption::read(m_p, p, &why))
    {
        return true;
    }

    std::cerr << "error: packages: " << why << "\n";
    return false;
}

bool Verbs::readJob(updraft::fleet::JobControl* j) const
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

bool Verbs::readVmCopy(updraft::fleet::Vms* v) const
{
    using updraft::fleet::Vms;

    if (m_p.values("vm").size() != 1 || m_p.values("as").empty() || !m_p.isSet("hypervisor") || !m_p.isSet("network"))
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

bool Verbs::readMinutes(std::optional<int>* out) const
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

bool Verbs::readAccount(updraft::fleet::AccountChange* c) const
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

bool Verbs::readVmOp(updraft::fleet::Vms* v) const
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
        VmEntry entry;
        entry.op = *op;
        entry.name = name;
        entry.snapshot = m_p.value("snapshot");

        v->vms.push_back(std::move(entry));
    }

    std::string why;

    if (Vms::read(Vms::toJson(*v), v, &why))
    {
        return true; // before a question is asked about it
    }

    std::cerr << "error: " << why << "\n";
    return false;
}

bool Verbs::readVms(updraft::fleet::Vms* v) const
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

bool Verbs::readMacro(const std::string& file, updraft::fleet::Macro* m)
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

bool Verbs::hashLocal(const std::string& path, updraft::fleet::Fetch* f)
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

bool Verbs::readScript(updraft::fleet::Script* s) const
{
    std::string why;

    if (ScriptOption::read(m_p, s, &why))
    {
        return true;
    }

    std::cerr << "error: " << why << "\n";
    return false;
}

int Verbs::installResult(const std::string& machine, const std::string& log, bool gone) const
{
    std::string why;
    const auto list = m_admin.call("GET", "/admin/machines/" + machine + "/installs", {}, &why);

    if (!list)
    {
        return notKnown(why);
    }

    for (const updraft::base::Json& i : (*list)["installs"].array())
    {
        if (i["log"].asString() != log)
        {
            continue;
        }

        std::cerr << "\n-- " << i["kind"].asString() << " " << i["product"].asString() << " " << i["version"].asString()
                  << ": " << i["state"].asString() << (i["truncated"].asBool() ? ", log truncated" : "") << "\n";

        const std::string& state = i["state"].asString();

        return state == "succeeded"                         ? kOk
               : state == "failed" || state == "rolledback" ? kFail
                                                            : kPending; // held, handed-off
    }

    return gone ? kFail : notKnown("no such install log");
}

int Verbs::result(const std::string& id, const std::string& machine, bool truncated) const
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

    for (const updraft::base::Json& m : (*all)["machines"].array())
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

        for (const updraft::base::Json& c : m["checks"].array())
        {
            std::cerr << "   " << (c["pass"].asBool() ? "pass " : "FAIL ") << c["name"].asString() << "\n";
        }

        return m["outcome"].asString() == "applied" ? kOk : kFail;
    }

    return notKnown("no result from that machine yet");
}

std::string Verbs::counted(const updraft::base::Json& list, const std::string& name, const std::string& count,
                           const std::string& sep)
{
    std::vector<std::string> parts;

    for (const updraft::base::Json& v : list.array())
    {
        parts.push_back(v[name].asString() + " ×" + num(v[count]));
    }

    return updraft::base::Text::join(parts, sep);
}

void Verbs::printProduct(const updraft::base::Json& pr, int stale, double maxRate)
{
    std::cout << pr["product"].asString() << ": " << num(pr["machines"]) << " machine(s)\n";
    std::cout << "  versions:   " << counted(pr["versions"], "version", "machines", "   ") << "\n";

    bool above = false;
    if (const std::string newestVersionLine = FleetCommand::newestVersionLine(pr, maxRate, &above);
        !newestVersionLine.empty())
    {
        char pct[32];

        std::snprintf(pct, sizeof pct, "%g", maxRate * 100);
        std::cout << "  " << newestVersionLine
                  << (above ? std::string("   <- above ") + pct + "%: consider pausing the rollout" : std::string())
                  << "\n";
    }

    std::vector<std::string> failures;
    std::vector<std::string> ready;

    for (const updraft::base::Json& f : pr["failures"].array())
    {
        failures.push_back(f["version"].asString() + " " + f["error_code"].asString() + " ×" + num(f["count"]));
    }

    std::cout << "  failures:   " << (failures.empty() ? "none" : updraft::base::Text::join(failures, ", ")) << "\n";
    std::cout << "  rollbacks:  " << num(pr["rollbacks"]) << "\n";

    for (const updraft::base::Json& r : pr["ready"].array())
    {
        ready.push_back(r["version"].asString() + " ×" + num(r["machines"]) + " (" + r["reason"].asString() + ")");
    }

    if (!ready.empty())
    {
        std::cout << "  downloaded: " << updraft::base::Text::join(ready, "   ") << "\n";
    }

    if (const std::string sch = counted(pr["scheduled"], "install_at", "machines", "   "); !sch.empty())
    {
        std::cout << "  installs at: " << sch << "\n";
    }

    const auto& staleList = pr["stale"].array();

    std::cout << "  not seen for " << stale
              << " day(s): " << (staleList.empty() ? "none" : std::to_string(staleList.size())) << "\n";

    for (const updraft::base::Json& m : staleList)
    {
        std::cout << "    " << m["machine"].asString() << "  " << m["version"].asString() << "  last seen "
                  << m["last_seen"].asString() << "\n";
    }
}
