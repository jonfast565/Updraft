#include "updraft/fleet/CommandCodec.h"

#include "ActionName.h"
#include "CommandField.h"
#include "CommandJson.h"
#include "FetchReader.h"
#include "ScriptReader.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Version.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet/Fetch.h"
#include "updraft/fleet/JobControl.h"
#include "updraft/fleet/TaskRun.h"
#include "updraft/model/Account.h"
#include "updraft/model/SealedLetter.h"

#include <cctype>

namespace updraft::fleet
{

using base::Crypto;
using base::Json;

namespace
{

const ActionName kActions[] =
{
    {
        CommandAction::CheckNow,
        "check-now"
    },
    {
        CommandAction::Pause,
        "pause"
    },
    {
        CommandAction::Resume,
        "resume"
    },
    {
        CommandAction::Install,
        "install"
    },
    {
        CommandAction::Rollback,
        "rollback"
    },
    {
        CommandAction::RunScript,
        "run-script"
    },
    {
        CommandAction::Fetch,
        "fetch"
    },
    {
        CommandAction::Netboot,
        "netboot"
    },
    {
        CommandAction::Packages,
        "packages"
    },
    {
        CommandAction::Vm,
        "vm"
    },
    {
        CommandAction::Job,
        "job"
    },
    {
        CommandAction::Desktop,
        "desktop"
    },
    {
        CommandAction::Macro,
        "macro"
    },
    {
        CommandAction::Terminal,
        "terminal"
    },
    {
        CommandAction::Restart,
        "restart"
    },
    {
        CommandAction::Collect,
        "collect"
    },
    {
        CommandAction::Wake,
        "wake"
    },
    {
        CommandAction::Uninstall,
        "uninstall"
    },
    {
        CommandAction::Message,
        "message"
    },
    {
        CommandAction::LocalAccount,
        "local-account"
    },
    {
        CommandAction::Manage,
        "manage"
    },
};

template <typename Valid>
bool readList(const Json& o, const char* key, Valid valid, std::size_t maxCount, std::vector<std::string>* out,
              std::string* why)
{
    if (!o.contains(key))
    {
        return true;
    }

    const Json& one = o[key];

    if (!one.isArray() || one.size() > maxCount)
    {
        return ScriptReader::refuse(why, std::string(key) + " must be a short list");
    }

    for (const Json& e : one.array())
    {
        if (!e.isString() || !valid(e.asString()))
        {
            return ScriptReader::refuse(why, std::string("invalid entry in ") + key);
        }

        out->push_back(e.asString());
    }

    return true;
}

}

bool CommandCodec::readTimes(const Json& o, Command* c, std::string* why)
{
    const auto issued = base::Time::parseIso(o["issued"].asString());
    const auto expires = base::Time::parseIso(o["expires"].asString());

    if (!issued || !expires)
    {
        return ScriptReader::refuse(why, "issued and expires must be ISO dates");
    }

    c->issued = *issued;
    c->expires = *expires;

    if (c->expires <= c->issued)
    {
        return ScriptReader::refuse(why, "expires must be after issued");
    }

    return true;
}

// Only machines that are named have a key in it.
bool CommandCodec::readSealedTargets(const Command& c, std::string* why)
{
    if (c.allMachines || !c.hostGroups.empty())
    {
        return ScriptReader::refuse(why, "a sealed script must name its machines");
    }

    return SealedLetter::readers(c.sealedScript) > c.machines.size() ||
           ScriptReader::refuse(why, "a sealed script needs a key for each machine and its approver");
}

bool CommandCodec::readTargets(const Json& o, Command* c, std::string* why)
{
    c->allMachines = o["all"].asBool(false);

    if (!readList(o, "machines", CommandField::hex, 1000, &c->machines, why))
    {
        return false;
    }

    const auto valid = [](std::string_view g)
    {
        return CommandField::name(g, 40);
    };

    if (!readList(o, "host_groups", valid, 20, &c->hostGroups, why))
    {
        return false;
    }

    const bool any = c->allMachines || !c->machines.empty() || !c->hostGroups.empty();

    // a grant is for one viewer and one machine: anything wider could have several machines answer it
    if (c->sessionGrant() && (c->allMachines || !c->hostGroups.empty() || c->machines.size() != 1))
    {
        return ScriptReader::refuse(why, CommandCodec::actionName(c->action) + " needs exactly one machine");
    }

    if (!c->sealedScript.empty() && !readSealedTargets(*c, why))
    {
        return false;
    }

    return any || ScriptReader::refuse(why, "a command needs targets (all, machines or host_groups)");
}

bool CommandCodec::readLicense(const Json& o, Command* c, std::string* why)
{
    if (!o.contains("accept_license"))
    {
        return true;
    }

    const Json& acceptLicense = o["accept_license"];

    c->acceptLicense = acceptLicense.asString();

    if (!acceptLicense.isString() || !CommandField::line(c->acceptLicense, 120))
    {
        return ScriptReader::refuse(why, "accept_license must be one line of at most 120 characters");
    }

    if (c->action != CommandAction::Install)
    {
        return ScriptReader::refuse(why, "accept_license belongs to install");
    }

    return true;
}

// The "netboot" list of a netboot command: required there (an empty list clears the profiles), refused elsewhere.
bool CommandCodec::readNetboot(const Json& o, Command* c, std::string* why)
{
    const bool netboot = c->action == CommandAction::Netboot;

    if (!o.contains("netboot"))
    {
        return !netboot || ScriptReader::refuse(why, "netboot needs its list of profiles");
    }

    if (!netboot)
    {
        return ScriptReader::refuse(why, "netboot belongs to the netboot action");
    }

    return Netboot::read(o["netboot"], &c->netboot, why);
}

// The "packages" object of a packages command: required there, refused elsewhere.
bool CommandCodec::readPackages(const Json& o, Command* c, std::string* why)
{
    const bool packages = c->action == CommandAction::Packages;

    if (!o.contains("packages"))
    {
        return !packages || ScriptReader::refuse(why, "packages needs an op and its packages");
    }

    if (!packages)
    {
        return ScriptReader::refuse(why, "packages belongs to the packages action");
    }

    return Packages::read(o["packages"], &c->packages, why);
}

// The "vms" list of a vm command: required there, refused elsewhere.
bool CommandCodec::readVms(const Json& o, Command* c, std::string* why)
{
    const bool vm = c->action == CommandAction::Vm;

    if (!o.contains("vms"))
    {
        return !vm || ScriptReader::refuse(why, "vm needs its list of virtual machines");
    }

    if (!vm)
    {
        return ScriptReader::refuse(why, "vms belongs to the vm action");
    }

    return Vms::read(o["vms"], &c->vms, why);
}

// The "collect" object of a collect command: required there, refused elsewhere.
bool CommandCodec::readCollect(const Json& o, Command* c, std::string* why)
{
    const bool collect = c->action == CommandAction::Collect;

    if (!o.contains("collect"))
    {
        return !collect || ScriptReader::refuse(why, "collect needs its names and a key");
    }

    if (!collect)
    {
        return ScriptReader::refuse(why, "collect belongs to the collect action");
    }

    return Collect::read(o["collect"], &c->collect, why);
}

// The "wake" object of a wake command: required there, refused elsewhere.
bool CommandCodec::readWake(const Json& o, Command* c, std::string* why)
{
    const bool wake = c->action == CommandAction::Wake;

    if (!o.contains("wake"))
    {
        return !wake || ScriptReader::refuse(why, "wake needs its hardware addresses");
    }

    if (!wake)
    {
        return ScriptReader::refuse(why, "wake belongs to the wake action");
    }

    return Wake::read(o["wake"], &c->wake, why);
}

// The "message" object of a message command: required there, refused elsewhere.
bool CommandCodec::readMessage(const Json& o, Command* c, std::string* why)
{
    const bool message = c->action == CommandAction::Message;

    if (!o.contains("message"))
    {
        return !message || ScriptReader::refuse(why, "message needs a title and a text");
    }

    if (!message)
    {
        return ScriptReader::refuse(why, "message belongs to the message action");
    }

    return UserMessage::read(o["message"], &c->message, why);
}

// The "local_account" object of a local-account command: required there, refused elsewhere.
bool CommandCodec::readLocalAccount(const Json& o, Command* c, std::string* why)
{
    const bool account = c->action == CommandAction::LocalAccount;

    if (!o.contains("local_account"))
    {
        return !account || ScriptReader::refuse(why, "local-account needs an account and what to do with it");
    }

    if (!account)
    {
        return ScriptReader::refuse(why, "local_account belongs to the local-account action");
    }

    return AccountChange::read(o["local_account"], &c->localAccount, why);
}

// The "schedule" of a run-script command, which may have none; refused elsewhere.
bool CommandCodec::readSchedule(const Json& o, Command* c, std::string* why)
{
    if (!o.contains("schedule"))
    {
        return true;
    }

    if (c->action != CommandAction::RunScript)
    {
        return ScriptReader::refuse(why, "schedule belongs to run-script");
    }

    if (c->id.size() > TaskRun::kMaxTaskId)
    {
        return ScriptReader::refuse(why, "the id of a scheduled command can have at most 47 characters");
    }

    TaskSchedule schedule;

    if (!TaskSchedule::read(o["schedule"], c->issued, &schedule, why))
    {
        return false;
    }

    c->schedule = std::move(schedule);
    return true;
}

// The "job" object of a job command: an op and the id of the command whose work it controls; nothing else.
bool CommandCodec::readJob(const Json& o, Command* c, std::string* why)
{
    const bool job = c->action == CommandAction::Job;

    if (!o.contains("job"))
    {
        return !job || ScriptReader::refuse(why, "job needs an op and a command");
    }

    if (!job)
    {
        return ScriptReader::refuse(why, "job belongs to the job action");
    }

    const Json& json = o["job"];

    if (!json.isObject())
    {
        return ScriptReader::refuse(why, "job must be an object");
    }

    for (const auto& [key, v] : json.object())
    {
        if (key != "op" && key != "command")
        {
            return ScriptReader::refuse(why, "job: unknown field " + key);
        }
    }

    const auto op = JobControl::opFromName(json["op"].asString());

    if (!json["op"].isString() || !op)
    {
        return ScriptReader::refuse(why, "job.op must be stop, pause or resume");
    }

    c->job.op = *op;
    c->job.command = json["command"].asString();

    if (!json["command"].isString() || !CommandField::name(c->job.command, 64))
    {
        return ScriptReader::refuse(why, "job.command must be a command id");
    }

    return true;
}

// The "desktop" object of a desktop command, and likewise "macro", "terminal" and "manage", each
// required there and refused elsewhere. Who asks is never in it: that is whose signature it has.
bool CommandCodec::readDesktop(const Json& o, Command* c, std::string* why)
{
    const bool desktop = c->action == CommandAction::Desktop;
    const bool macro = c->action == CommandAction::Macro;
    const bool terminal = c->action == CommandAction::Terminal;
    const bool manage = c->action == CommandAction::Manage;

    if (o.contains("desktop") != desktop)
    {
        return ScriptReader::refuse(why, desktop ? "desktop needs its grant" : "desktop belongs to the desktop action");
    }

    if (o.contains("macro") != macro)
    {
        return ScriptReader::refuse(why, macro ? "macro needs its steps" : "macro belongs to the macro action");
    }

    if (o.contains("terminal") != terminal)
    {
        return ScriptReader::refuse(why,
                                    terminal ? "terminal needs its grant" : "terminal belongs to the terminal action");
    }

    if (o.contains("manage") != manage)
    {
        return ScriptReader::refuse(why, manage ? "manage needs its grant" : "manage belongs to the manage action");
    }

    if (!desktop && !macro && !terminal && !manage)
    {
        return true;
    }

    if (manage)
    {
        return ManageGrant::read(o["manage"], &c->manage, why);
    }

    if (terminal)
    {
        return TerminalGrant::read(o["terminal"], &c->terminal, why);
    }

    return desktop ? DesktopGrant::read(o["desktop"], &c->desktop, why) : Macro::read(o["macro"], &c->macro, why);
}

Json CommandCodec::fetchJson(const Fetch& f)
{
    Json json;

    return json.set("name", f.name).set("url", f.url).set("sha256", f.sha256).set("size", f.size);
}

bool CommandCodec::readAction(const Json& o, Command* c, std::string* why)
{
    const auto action = CommandCodec::actionFromName(o["action"].asString());

    if (!action)
    {
        return ScriptReader::refuse(why, "unknown action");
    }

    c->action = *action;
    c->product = o["product"].asString();
    c->version = o["version"].asString();
    c->overrideWindow = o["override_window"].asBool(false);

    if (!readLicense(o, c, why) || !ScriptReader::read(o, c, why) || !FetchReader::read(o, c, why) ||
        !readNetboot(o, c, why) || !readPackages(o, c, why) || !readVms(o, c, why) || !readJob(o, c, why) ||
        !readCollect(o, c, why) || !readWake(o, c, why) || !readMessage(o, c, why) || !readLocalAccount(o, c, why) ||
        !readSchedule(o, c, why) || !readDesktop(o, c, why))
    {
        return false;
    }

    // when a machine restarts is its owner's to say
    if (*action == CommandAction::Restart && c->overrideWindow)
    {
        return ScriptReader::refuse(why, "restart cannot override the window");
    }

    const bool needsProduct =
        *action == CommandAction::Install || *action == CommandAction::Rollback || *action == CommandAction::Uninstall;
    if (needsProduct && !CommandField::name(c->product, 100))
    {
        return ScriptReader::refuse(why, "install, rollback and uninstall need a product");
    }

    if (*action == CommandAction::Install && !base::Version::parse(c->version))
    {
        return ScriptReader::refuse(why, "install needs a semantic version");
    }

    return true;
}

bool CommandCodec::readHeader(const Json& o, Command* c, std::string* why)
{
    const auto v = o["v"].integer();

    if (v != 1 && v != 2)
    {
        return ScriptReader::refuse(why, "unsupported command version");
    }

    c->needsTwo = v == 2;
    c->id = o["id"].asString();

    if (!CommandCodec::validId(c->id) || !TaskRun::taskOf(c->id).empty())
    {
        return ScriptReader::refuse(why, "invalid command id");
    }

    c->account = o["account"].asString();

    if (!Account::validId(c->account))
    {
        return ScriptReader::refuse(why, "invalid account");
    }

    const auto serial = o["serial"].integer();

    if (!serial || *serial < 1 || *serial > (std::int64_t(1) << 53))
    {
        return ScriptReader::refuse(why, "invalid serial");
    }

    c->serial = *serial;
    return true;
}

bool CommandCodec::validId(std::string_view id)
{
    return CommandField::name(id, 64);
}

std::string CommandCodec::actionName(CommandAction a)
{
    for (const ActionName& x : kActions)
    {
        if (x.a == a)
        {
            return x.name;
        }
    }

    return {};
}

std::optional<CommandAction> CommandCodec::actionFromName(std::string_view name)
{
    for (const ActionName& x : kActions)
    {
        if (name == x.name)
        {
            return x.a;
        }
    }

    return std::nullopt;
}

// What only a command of its action carries.
void CommandCodec::setPayload(const Command& c, Json* json)
{
    if (c.action == CommandAction::Message)
    {
        json->set("message", UserMessage::toJson(c.message));
    }

    if (c.action == CommandAction::LocalAccount)
    {
        json->set("local_account", AccountChange::toJson(c.localAccount));
    }

    if (c.action == CommandAction::Fetch)
    {
        json->set("fetch", fetchJson(c.fetch));
    }

    if (c.action == CommandAction::Netboot)
    {
        json->set("netboot", Netboot::toJson(c.netboot));
    }

    if (c.action == CommandAction::Packages)
    {
        json->set("packages", Packages::toJson(c.packages));
    }

    if (c.action == CommandAction::Collect)
    {
        json->set("collect", Collect::toJson(c.collect));
    }

    if (c.action == CommandAction::Wake)
    {
        json->set("wake", Wake::toJson(c.wake));
    }

    if (c.action == CommandAction::Vm)
    {
        json->set("vms", Vms::toJson(c.vms));
    }

    if (c.action == CommandAction::Job)
    {
        json->set("job", Json().set("op", JobControl::opName(c.job.op)).set("command", c.job.command));
    }

    if (c.action == CommandAction::Desktop)
    {
        json->set("desktop", DesktopGrant::toJson(c.desktop));
    }

    if (c.action == CommandAction::Terminal)
    {
        json->set("terminal", TerminalGrant::toJson(c.terminal));
    }

    if (c.action == CommandAction::Manage)
    {
        json->set("manage", ManageGrant::toJson(c.manage));
    }

    if (c.action == CommandAction::Macro)
    {
        json->set("macro", Macro::toJson(c.macro));
    }
}

void CommandCodec::setTargets(const Command& c, Json* json)
{
    if (c.allMachines)
    {
        json->set("all", true);
    }

    if (!c.machines.empty())
    {
        json->set("machines", CommandJson::stringArray(c.machines));
    }

    if (!c.hostGroups.empty())
    {
        json->set("host_groups", CommandJson::stringArray(c.hostGroups));
    }
}

std::string CommandCodec::encode(const Command& c)
{
    Json json;

    json.set("v", c.needsTwo ? 2 : 1)
        .set("id", c.id)
        .set("account", c.account)
        .set("serial", c.serial)
        .set("issued", base::Time::toIso(c.issued))
        .set("expires", base::Time::toIso(c.expires))
        .set("action", actionName(c.action));

    if (!c.product.empty())
    {
        json.set("product", c.product);
    }

    if (!c.version.empty())
    {
        json.set("version", c.version);
    }

    if (c.overrideWindow)
    {
        json.set("override_window", true);
    }

    if (!c.acceptLicense.empty())
    {
        json.set("accept_license", c.acceptLicense);
    }

    if (c.action == CommandAction::RunScript)
    {
        json.set("script", c.sealedScript.empty() ? CommandJson::scriptJson(c.script)
                                                  : Json().set("sealed", Crypto::toBase64(c.sealedScript)));
    }

    if (c.schedule)
    {
        json.set("schedule", TaskSchedule::toJson(*c.schedule));
    }

    setPayload(c, &json);
    setTargets(c, &json);
    return json.dump();
}

std::optional<Command> CommandCodec::decode(std::string_view json, std::string* why)
{
    if (json.size() > kMaxSealedBytes)
    {
        ScriptReader::refuse(why, "command too large");
        return std::nullopt;
    }

    const auto parsed = Json::parse(json);

    if (!parsed || !parsed->isObject())
    {
        ScriptReader::refuse(why, "command is not a JSON object");
        return std::nullopt;
    }

    Command command;

    if (!readHeader(*parsed, &command, why) || !readTimes(*parsed, &command, why) ||
        !readAction(*parsed, &command, why) || !readTargets(*parsed, &command, why))
    {
        return std::nullopt;
    }

    if (json.size() > (command.sealedScript.empty() ? limitFor(command.action) : kMaxSealedBytes))
    {
        ScriptReader::refuse(why, "command too large");
        return std::nullopt;
    }

    return command;
}

} // namespace updraft::fleet
