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

    const auto parsedVersion = base::Version::parse(base::Text::trimmed(version));

    if (!parsedVersion)
    {
        return "Enter a version such as 2.1.0.";
    }

    c.version = parsedVersion->toString();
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

    if (action == CommandAction::Files)
    {
        return refuse("Open the machine's Files window to see or change them.");
    }

    if (action == CommandAction::FileJob)
    {
        return refuse("Say what is to be done with which files.");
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

    Command command;
    command.action = action;

    if (std::string text = fillAction(command, product, version, overrideWindow, acceptLicense); !text.empty())
    {
        return refuse(text);
    }

    return finish(std::move(command), target, now, lastSerial, validForMinutes);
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

    Command command;
    command.action = CommandAction::RunScript;
    command.script = script;

    return finish(std::move(command), target, now, lastSerial, validForMinutes);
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

// A command that is one object, read once more by the parser that the machines use.
template <class T>
BuiltCommand CommandBuilder::buildPart(CommandAction action, T Command::* part, const T& given, const Refusal& words,
                                       const CommandTarget& target, base::TimePoint now, std::int64_t lastSerial,
                                       int validForMinutes)
{
    Command command;
    command.action = action;

    std::string why;
    if (!T::read(T::toJson(given), &(command.*part), &why))
    {
        return refuse(words.before + why + words.after);
    }

    return finish(std::move(command), target, now, lastSerial, validForMinutes);
}

CommandTarget CommandBuilder::only(const std::string& machine)
{
    CommandTarget target;
    target.machines = { machine };

    return target;
}

BuiltCommand CommandBuilder::buildMessage(const UserMessage& message, const CommandTarget& target, base::TimePoint now,
                                          std::int64_t lastSerial, int validForMinutes)
{
    return buildPart(CommandAction::Message, &Command::message, message, { "", "." }, target, now, lastSerial,
                     validForMinutes);
}

BuiltCommand CommandBuilder::buildAccount(const AccountChange& change, const CommandTarget& target, base::TimePoint now,
                                          std::int64_t lastSerial, int validForMinutes)
{
    return buildPart(CommandAction::LocalAccount, &Command::localAccount, change, { "", "." }, target, now, lastSerial,
                     validForMinutes);
}

BuiltCommand CommandBuilder::buildCollect(const Collect& collect, const CommandTarget& target, base::TimePoint now,
                                          std::int64_t lastSerial, int validForMinutes)
{
    return buildPart(CommandAction::Collect, &Command::collect, collect, { "", "" }, target, now, lastSerial,
                     validForMinutes);
}

BuiltCommand CommandBuilder::buildWake(const Wake& wake, const CommandTarget& target, base::TimePoint now,
                                       std::int64_t lastSerial, int validForMinutes)
{
    return buildPart(CommandAction::Wake, &Command::wake, wake, { "", "" }, target, now, lastSerial, validForMinutes);
}

// It is sealed once its account and its machines are known.
BuiltCommand CommandBuilder::buildFileJob(const FileJob& job, const CommandTarget& target, base::TimePoint now,
                                          std::int64_t lastSerial, int validForMinutes)
{
    if (const std::string why = job.op.problemAnywhere(); !why.empty())
    {
        return refuse("This can't be done: " + why + ".");
    }

    if (job.letter().size() > FileJob::kMaxLetter)
    {
        return refuse("That are too many names for one command. Take a folder, or send it in parts.");
    }

    Command command;
    command.action = CommandAction::FileJob;
    command.fileJob = job;

    return finish(std::move(command), target, now, lastSerial, validForMinutes);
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

    Command command;
    command.action = CommandAction::Fetch;
    command.fetch = fetch;
    command.fetch.sha256 = base::Text::lower(fetch.sha256);

    return finish(std::move(command), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildNetboot(const Netboot& netboot, const CommandTarget& target, base::TimePoint now,
                                          std::int64_t lastSerial, int validForMinutes)
{
    Command command;
    command.action = CommandAction::Netboot;
    command.netboot = netboot;

    std::string why;
    if (!Netboot::read(Netboot::toJson(netboot), &command.netboot, &why, true))
    {
        return refuse("The boot profiles are not valid: " + why + '.');
    }

    return finish(std::move(command), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildPackages(const Packages& packages, const CommandTarget& target, base::TimePoint now,
                                           std::int64_t lastSerial, int validForMinutes)
{
    return buildPart(CommandAction::Packages, &Command::packages, packages, { "The packages are not valid: ", "." },
                     target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildVms(const Vms& vms, const CommandTarget& target, base::TimePoint now,
                                      std::int64_t lastSerial, int validForMinutes)
{
    return buildPart(CommandAction::Vm, &Command::vms, vms, { "The virtual machines are not valid: ", "." }, target,
                     now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildJob(const JobControl& job, const CommandTarget& target, base::TimePoint now,
                                      std::int64_t lastSerial, int validForMinutes)
{
    Command command;
    command.action = CommandAction::Job;
    command.job = job;
    command.job.command = base::Text::trimmed(job.command);

    if (command.job.command.empty() && command.job.operation == 0)
    {
        return refuse("Name the command whose work it controls (its id, such as cmd-1a2b3c4d5e6f7a8b).");
    }

    return finish(std::move(command), target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildVmOp(VmEntry::Op op, const std::vector<std::string>& names,
                                       const CommandTarget& target, base::TimePoint now, std::int64_t lastSerial,
                                       int validForMinutes, std::string_view snapshot)
{
    if (op == VmEntry::Op::Create)
    {
        return refuse("Creating a VM needs its whole description: use a VM list.");
    }

    Vms vms;

    for (const std::string& n : names)
    {
        VmEntry entry;
        entry.op = op;
        entry.name = n;
        entry.snapshot = snapshot;

        vms.vms.push_back(std::move(entry));
    }

    return buildVms(vms, target, now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildDesktop(const DesktopGrant& grant, const std::string& machine, base::TimePoint now,
                                          std::int64_t lastSerial, int validForMinutes)
{
    return buildPart(CommandAction::Desktop, &Command::desktop, grant, { "The session is not valid: ", "." },
                     only(machine), now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildTerminal(const TerminalGrant& grant, const std::string& machine, base::TimePoint now,
                                           std::int64_t lastSerial, int validForMinutes)
{
    return buildPart(CommandAction::Terminal, &Command::terminal, grant, { "The session is not valid: ", "." },
                     only(machine), now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildManage(const ManageGrant& grant, const std::string& machine, base::TimePoint now,
                                         std::int64_t lastSerial, int validForMinutes)
{
    return buildPart(CommandAction::Manage, &Command::manage, grant, { "The session is not valid: ", "." },
                     only(machine), now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildFiles(const FilesGrant& grant, const std::string& machine, base::TimePoint now,
                                        std::int64_t lastSerial, int validForMinutes)
{
    return buildPart(CommandAction::Files, &Command::files, grant, { "The session is not valid: ", "." }, only(machine),
                     now, lastSerial, validForMinutes);
}

BuiltCommand CommandBuilder::buildMacro(const Macro& macro, const CommandTarget& target, base::TimePoint now,
                                        std::int64_t lastSerial, int validForMinutes)
{
    Command command;
    command.action = CommandAction::Macro;

    std::string why;
    if (!Macro::read(Macro::toJson(macro), &command.macro, &why))
    {
        return refuse("The macro is not valid: " + why + '.');
    }

    if (CommandCodec::encode(command).size() > CommandCodec::kMaxPayloadBytes)
    {
        return refuse("The macro is too long: a command can hold 64 KiB.");
    }

    return finish(std::move(command), target, now, lastSerial, validForMinutes);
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

    if (c.action == CommandAction::FileJob)
    {
        return { c, {} }; // nobody takes one that is in the clear; the sealer reads it back once it is encrypted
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
        A::Restart, A::Uninstall, A::Message, A::FileJob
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

    Command command = sent;

    command.machines.clear();
    command.hostGroups.clear();

    const auto valid =
        duration_cast<minutes>(sent.expires - sent.issued).count(); // half a minute more than was asked for

    return finish(std::move(command), target, now, lastSerial, int(std::clamp<std::int64_t>(valid, 1, 30 * 24 * 60)));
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
