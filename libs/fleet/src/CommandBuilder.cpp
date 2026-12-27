#include "updraft/fleet/CommandBuilder.h"

#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/model/Account.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/fleet/CommandCodec.h"

#include <algorithm>

namespace updraft::fleet
{

BuiltCommand CommandBuilder::refuse(std::string why)
{
    return { std::nullopt, std::move(why) };
}

// Fills action-specific fields; an error sentence when they are not acceptable.
std::string CommandBuilder::fillAction(Command& c, std::string_view product, std::string_view version,
                                       bool overrideWindow, std::string_view acceptLicense)
{
    if (CommandBuilder::needsProduct(c.action))
    {
        c.product = base::Text::trimmed(product);

        if (c.product.empty())
        {
            return "Choose a product.";
        }
    }

    if (c.action != CommandAction::Install)
    {
        return {};
    }

    const auto v = base::Version::parse(base::Text::trimmed(version));

    if (!v)
    {
        return "Enter a version such as 2.1.0.";
    }

    c.version = v->toString();
    c.overrideWindow = overrideWindow;
    c.acceptLicense = base::Text::trimmed(acceptLicense);
    return {};
}

BuiltCommand CommandBuilder::build(CommandAction action, std::string_view product, std::string_view version,
                                   const CommandTarget& target, bool overrideWindow, base::TimePoint now,
                                   std::int64_t lastSerial, int validForMinutes, std::string_view acceptLicense)
{
    if (action == CommandAction::RunScript)
    {
        return refuse("Choose a script to run.");
    }

    if (action == CommandAction::Fetch)
    {
        return refuse("Choose a file to download.");
    }

    if (action == CommandAction::Netboot)
    {
        return refuse("Choose a file of boot profiles.");
    }

    if (action == CommandAction::Desktop)
    {
        return refuse("Open the machine's Desktop window to see or control its screen.");
    }

    if (action == CommandAction::Terminal)
    {
        return refuse("Open the machine's Terminal window to use a shell on it.");
    }

    if (action == CommandAction::Manage)
    {
        return refuse("Open the machine's Services and logs window to see or control them.");
    }

    if (action == CommandAction::Macro)
    {
        return refuse("Choose a macro to play.");
    }

    if (action == CommandAction::Collect)
    {
        return refuse("Name what to collect.");
    }

    if (action == CommandAction::Wake)
    {
        return refuse("Choose the machines to wake.");
    }

    if (action == CommandAction::Message)
    {
        return refuse("Write the message.");
    }

    if (action == CommandAction::LocalAccount)
    {
        return refuse("Name the account.");
    }

    Command c;
    c.action = action;

    if (std::string e = fillAction(c, product, version, overrideWindow, acceptLicense); !e.empty())
    {
        return refuse(e);
    }

    return finish(std::move(c), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildScript(const Script& script, const CommandTarget& target, base::TimePoint now,
                                         std::int64_t lastSerial, int validForMinutes)
{
    if (script.body.empty())
    {
        return refuse("The script is empty.");
    }

    if (script.body.size() > Script::kMaxBody)
    {
        return refuse("A script can be at most 48 KiB.");
    }

    Command c;
    c.action = CommandAction::RunScript;
    c.script = script;
    return finish(std::move(c), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::scheduled(BuiltCommand script, const TaskSchedule& schedule)
{
    if (!script.command)
    {
        return script;
    }

    if (std::string bad = schedule.problem(script.command->issued); !bad.empty())
    {
        return refuse(bad + '.');
    }

    script.command->schedule = schedule;
    std::string why;
    return CommandCodec::decode(wireOf(*script.command), &why) ? script : refuse(why);
}

BuiltCommand CommandBuilder::buildMessage(const UserMessage& message, const CommandTarget& target, base::TimePoint now,
                                          std::int64_t lastSerial, int validForMinutes)
{
    Command c;
    c.action = CommandAction::Message;

    std::string why;
    if (!UserMessage::read(UserMessage::toJson(message), &c.message, &why))
    {
        return refuse(why + '.');
    }

    return finish(std::move(c), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildAccount(const AccountChange& change, const CommandTarget& target, base::TimePoint now,
                                          std::int64_t lastSerial, int validForMinutes)
{
    Command c;
    c.action = CommandAction::LocalAccount;

    std::string why;
    if (!AccountChange::read(AccountChange::toJson(change), &c.localAccount, &why))
    {
        return refuse(why + '.');
    }

    return finish(std::move(c), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildCollect(const Collect& collect, const CommandTarget& target, base::TimePoint now,
                                          std::int64_t lastSerial, int validForMinutes)
{
    Command c;
    c.action = CommandAction::Collect;

    std::string why;
    if (!Collect::read(Collect::toJson(collect), &c.collect, &why))
    {
        return refuse(why);
    }

    return finish(std::move(c), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildWake(const Wake& wake, const CommandTarget& target, base::TimePoint now,
                                       std::int64_t lastSerial, int validForMinutes)
{
    Command c;
    c.action = CommandAction::Wake;

    std::string why;
    if (!Wake::read(Wake::toJson(wake), &c.wake, &why))
    {
        return refuse(why);
    }

    return finish(std::move(c), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildFetch(const Fetch& fetch, const CommandTarget& target, base::TimePoint now,
                                        std::int64_t lastSerial, int validForMinutes)
{
    if (!Fetch::validName(fetch.name))
    {
        return refuse("Name the file: letters, digits, dots, dashes and underscores, not starting with a dot.");
    }

    if (!Fetch::validUrl(fetch.url))
    {
        return refuse("The address must be https (or http to this machine) and carry no user name or password.");
    }

    if (fetch.sha256.size() != 64)
    {
        return refuse("Give the file's SHA-256: 64 hexadecimal digits.");
    }

    if (fetch.size < 1 || fetch.size > Fetch::kMaxSize)
    {
        return refuse("Give the file's size in bytes (at most 64 GiB).");
    }

    Command c;
    c.action = CommandAction::Fetch;
    c.fetch = fetch;
    c.fetch.sha256 = base::Text::lower(fetch.sha256);
    return finish(std::move(c), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildNetboot(const Netboot& netboot, const CommandTarget& target, base::TimePoint now,
                                          std::int64_t lastSerial, int validForMinutes)
{
    Command c;
    c.action = CommandAction::Netboot;
    c.netboot = netboot;

    std::string why;
    if (!Netboot::read(Netboot::toJson(netboot), &c.netboot, &why, true))
    {
        return refuse("The boot profiles are not valid: " + why + '.');
    }

    return finish(std::move(c), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildPackages(const Packages& packages, const CommandTarget& target, base::TimePoint now,
                                           std::int64_t lastSerial, int validForMinutes)
{
    Command c;
    c.action = CommandAction::Packages;

    std::string why;
    if (!Packages::read(Packages::toJson(packages), &c.packages, &why))
    {
        return refuse("The packages are not valid: " + why + '.');
    }

    return finish(std::move(c), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildVms(const Vms& vms, const CommandTarget& target, base::TimePoint now,
                                      std::int64_t lastSerial, int validForMinutes)
{
    Command c;
    c.action = CommandAction::Vm;

    std::string why;
    if (!Vms::read(Vms::toJson(vms), &c.vms, &why))
    {
        return refuse("The virtual machines are not valid: " + why + '.');
    }

    return finish(std::move(c), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildJob(const JobControl& job, const CommandTarget& target, base::TimePoint now,
                                      std::int64_t lastSerial, int validForMinutes)
{
    Command c;
    c.action = CommandAction::Job;
    c.job = job;
    c.job.command = base::Text::trimmed(job.command);

    if (c.job.command.empty())
    {
        return refuse("Name the command whose work it controls (its id, such as cmd-1a2b3c4d5e6f7a8b).");
    }

    return finish(std::move(c), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildVmOp(VmEntry::Op op, const std::vector<std::string>& names,
                                       const CommandTarget& target, base::TimePoint now, std::int64_t lastSerial,
                                       int validForMinutes, std::string_view snapshot)
{
    if (op == VmEntry::Op::Create)
    {
        return refuse("Creating a VM needs its whole description: use a VM list.");
    }

    Vms v;

    for (const std::string& n : names)
    {
        VmEntry e;
        e.op = op;
        e.name = n;
        e.snapshot = snapshot;
        v.vms.push_back(std::move(e));
    }

    return buildVms(v, target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildDesktop(const DesktopGrant& grant, const std::string& machine, base::TimePoint now,
                                          std::int64_t lastSerial, int validForMinutes)
{
    Command c;
    c.action = CommandAction::Desktop;

    std::string why;
    if (!DesktopGrant::read(DesktopGrant::toJson(grant), &c.desktop, &why))
    {
        return refuse("The session is not valid: " + why + '.');
    }

    CommandTarget target;
    target.machines = { machine };
    return finish(std::move(c), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildTerminal(const TerminalGrant& grant, const std::string& machine, base::TimePoint now,
                                           std::int64_t lastSerial, int validForMinutes)
{
    Command c;
    c.action = CommandAction::Terminal;

    std::string why;
    if (!TerminalGrant::read(TerminalGrant::toJson(grant), &c.terminal, &why))
    {
        return refuse("The session is not valid: " + why + '.');
    }

    CommandTarget target;
    target.machines = { machine };
    return finish(std::move(c), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildManage(const ManageGrant& grant, const std::string& machine, base::TimePoint now,
                                         std::int64_t lastSerial, int validForMinutes)
{
    Command c;
    c.action = CommandAction::Manage;

    std::string why;
    if (!ManageGrant::read(ManageGrant::toJson(grant), &c.manage, &why))
    {
        return refuse("The session is not valid: " + why + '.');
    }

    CommandTarget target;
    target.machines = { machine };
    return finish(std::move(c), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildMacro(const Macro& macro, const CommandTarget& target, base::TimePoint now,
                                        std::int64_t lastSerial, int validForMinutes)
{
    Command c;
    c.action = CommandAction::Macro;

    std::string why;
    if (!Macro::read(Macro::toJson(macro), &c.macro, &why))
    {
        return refuse("The macro is not valid: " + why + '.');
    }

    if (CommandCodec::encode(c).size() > CommandCodec::kMaxPayloadBytes)
    {
        return refuse("The macro is too long: a command can hold 64 KiB.");
    }

    return finish(std::move(c), target, now, lastSerial, validForMinutes);
}

// As it will travel. Whose command it is, is known only once somebody signs it: until then the longest name stands in,
// so it fits whoever does.
std::string CommandBuilder::wireOf(Command c)
{
    if (c.account.empty())
    {
        c.account = std::string(Account::kMaxId, 'x');
    }

    return CommandCodec::encode(c);
}

// Targets, id, serial and times, then a round trip through the codec so a command it would refuse is never signed.
BuiltCommand CommandBuilder::finish(Command c, const CommandTarget& target, base::TimePoint now,
                                    std::int64_t lastSerial, int validForMinutes)
{
    using namespace std::chrono;

    if (target.isEmpty())
    {
        return refuse("Choose who should receive it.");
    }

    if (validForMinutes < 1 || validForMinutes > 30 * 24 * 60)
    {
        return refuse("A command must be valid for between a minute and 30 days.");
    }

    c.allMachines = target.all;

    if (!target.all)
    {
        c.machines = target.machines;
        c.hostGroups = target.groups;
    }

    c.account.clear();
    c.id = "cmd-" + base::Crypto::toHex(base::Crypto::randomBytes(8));
    const auto nowSecs = time_point_cast<seconds>(now);
    c.serial = std::max<std::int64_t>(lastSerial + 1, nowSecs.time_since_epoch().count());
    c.issued = nowSecs - seconds(30); // a little in the past: agents refuse commands dated in the future
    c.expires = nowSecs + minutes(validForMinutes);
    const std::string wire = wireOf(c);

    if (wire.size() > CommandCodec::limitFor(c.action) && c.action == CommandAction::RunScript)
    {
        return refuse(
            "The script, its arguments and the machines named are too much for one command (64 KiB once written as JSON). Shorten the script, or pick host groups instead of naming machines.");
    }

    if (wire.size() > CommandCodec::limitFor(c.action) &&
        (c.action == CommandAction::Netboot || c.action == CommandAction::Vm))
    {
        return refuse(
            "The list is too long for one command. Split it, or pick host groups instead of naming machines.");
    }

    if (wire.size() > CommandCodec::limitFor(c.action))
    {
        return refuse("That is too many machines to name one by one. Pick host groups, or everyone.");
    }

    std::string why;
    if (!CommandCodec::decode(wire, &why))
    {
        return refuse(why);
    }

    return { c, {} };
}

// Left out: grants and macros (made for one session), a wake or a job control (made for one moment), and a network
// boot, which would install its machines over again. A collected file is sealed to whoever signed the first time.
bool CommandBuilder::repeatable(CommandAction a)
{
    using A = CommandAction;

    static const std::vector<A> fine
    {
        A::Install, A::Rollback, A::CheckNow, A::Pause, A::Resume, A::RunScript, A::Fetch, A::Packages, A::Vm,
        A::Restart, A::Uninstall, A::Message
    };

    return std::find(fine.begin(), fine.end(), a) != fine.end();
}

BuiltCommand CommandBuilder::again(const Command& sent, const CommandTarget& target, base::TimePoint now,
                                   std::int64_t lastSerial)
{
    using namespace std::chrono;

    if (!repeatable(sent.action))
    {
        return refuse("That can't be resent. Create a new one.");
    }

    if (!sent.sealedScript.empty())
    {
        return refuse("The script is encrypted for its machines: open it first.");
    }

    const auto matches = [](const VmEntry& e)
    {
        return Vms::needsConfirmation(e.op);
    };

    if (std::any_of(sent.vms.vms.begin(), sent.vms.vms.end(), matches))
    {
        return refuse("It deletes data for good. Create a new command.");
    }

    if (sent.action == CommandAction::Packages && !sent.packages.until.empty() &&
        sent.packages.until <= base::Time::toIso(now).substr(0, 10))
    {
        return refuse("The day that hold was to end has passed. Choose a new one.");
    }

    if (sent.schedule)
    {
        // its last day is counted from when it is issued
        if (std::string bad = sent.schedule->problem(now); !bad.empty())
        {
            return refuse(bad + ". Schedule it anew.");
        }
    }

    Command c = sent;
    c.machines.clear();
    c.hostGroups.clear();
    const auto valid =
        duration_cast<minutes>(sent.expires - sent.issued).count(); // half a minute more than was asked for
    return finish(std::move(c), target, now, lastSerial, int(std::clamp<std::int64_t>(valid, 1, 30 * 24 * 60)));
}

BuiltCommand CommandBuilder::byTwoPeople(BuiltCommand built)
{
    if (!built.command)
    {
        return built;
    }

    built.command->needsTwo = true;
    std::string why;
    return CommandCodec::decode(wireOf(*built.command), &why) ? built : refuse(why);
}

std::int64_t CommandBuilder::highestSerial(const base::Json& commands, std::string_view account, std::int64_t ceiling)
{
    std::int64_t best = 0;

    for (const base::Json& v : commands.array())
    {
        if (const std::int64_t serial = v["serial"].asInt(0); v["account"].asString() == account && serial <= ceiling)
        {
            best = std::max(best, serial);
        }
    }

    return best;
}

} // namespace updraft::fleet
