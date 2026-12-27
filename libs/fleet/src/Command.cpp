#include "updraft/fleet/Command.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/base/Version.h"
#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/model/SealedLetter.h"
#include "updraft/model/TrustFile.h"

#include <algorithm>
#include <cctype>

namespace updraft::fleet
{

using base::Crypto;
using base::Json;

namespace
{

struct ActionName
{
    CommandAction a;
    const char* name;
};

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

struct JobOpName
{
    JobControl::Op op;
    const char* name;
};

const JobOpName kJobOps[] =
{
    {
        JobControl::Op::Stop,
        "stop"
    },
    {
        JobControl::Op::Pause,
        "pause"
    },
    {
        JobControl::Op::Resume,
        "resume"
    }
};

struct KindName
{
    ScriptCheck::Kind k;
    const char* name;
};

const KindName kKinds[] =
{
    {
        ScriptCheck::Kind::ExitCode,
        "exit-code"
    },
    {
        ScriptCheck::Kind::OutputContains,
        "output-contains"
    },
    {
        ScriptCheck::Kind::FileExists,
        "file-exists"
    },
    {
        ScriptCheck::Kind::Program,
        "program"
    },
};

// Field rules. Each accepts the whole string or nothing (no trailing newline slips through).
class Field
{
public:
    static bool hex(std::string_view s)
    {
        return span(s, 8, 64) && all(s,
                                     [](char c)
                                     {
                                         return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                                     });
    }

    static bool name(std::string_view s, std::size_t max) { return span(s, 1, max) && all(s, nameChar); }

    // One line: no control characters, at most `max` UTF-16 units.
    static bool line(std::string_view s, std::size_t max)
    {
        const std::size_t n = base::Text::utf16Length(s);
        return n >= 1 && n <= max &&
               all(s,
                   [](char c)
                   {
                       return static_cast<unsigned char>(c) >= 0x20;
                   });
    }

private:
    static bool span(std::string_view s, std::size_t lo, std::size_t hi) { return s.size() >= lo && s.size() <= hi; }

    template <typename P>
    static bool all(std::string_view s, P p)
    {
        return std::all_of(s.begin(), s.end(), p);
    }

    static bool nameChar(char c)
    {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
               c == '-';
    }
};

bool refuse(std::string* why, const std::string& msg)
{
    if (why)
    {
        *why = msg;
    }

    return false;
}

template <typename Valid>
bool readList(const Json& o, const char* key, Valid valid, std::size_t maxCount, std::vector<std::string>* out,
              std::string* why)
{
    if (!o.contains(key))
    {
        return true;
    }

    const Json& v = o[key];

    if (!v.isArray() || v.size() > maxCount)
    {
        return refuse(why, std::string(key) + " must be a short list");
    }

    for (const Json& e : v.array())
    {
        if (!e.isString() || !valid(e.asString()))
        {
            return refuse(why, std::string("invalid entry in ") + key);
        }

        out->push_back(e.asString());
    }

    return true;
}

bool readTimes(const Json& o, Command* c, std::string* why)
{
    const auto issued = base::Time::parseIso(o["issued"].asString());
    const auto expires = base::Time::parseIso(o["expires"].asString());

    if (!issued || !expires)
    {
        return refuse(why, "issued and expires must be ISO dates");
    }

    c->issued = *issued;
    c->expires = *expires;

    if (c->expires <= c->issued)
    {
        return refuse(why, "expires must be after issued");
    }

    return true;
}

// Only machines that are named have a key in it.
bool readSealedTargets(const Command& c, std::string* why)
{
    if (c.allMachines || !c.hostGroups.empty())
    {
        return refuse(why, "a sealed script must name its machines");
    }

    return SealedLetter::readers(c.sealedScript) > c.machines.size() ||
           refuse(why, "a sealed script needs a key for each machine and its approver");
}

bool readTargets(const Json& o, Command* c, std::string* why)
{
    c->allMachines = o["all"].asBool(false);

    if (!readList(o, "machines", Field::hex, 1000, &c->machines, why))
    {
        return false;
    }

    if (!readList(
            o, "host_groups",
            [](std::string_view g)
            {
                return Field::name(g, 40);
            },
            20, &c->hostGroups, why))
    {
        return false;
    }

    const bool any = c->allMachines || !c->machines.empty() || !c->hostGroups.empty();

    // a grant is for one viewer and one machine: anything wider could have several machines answer it
    if (c->sessionGrant() && (c->allMachines || !c->hostGroups.empty() || c->machines.size() != 1))
    {
        return refuse(why, CommandCodec::actionName(c->action) + " needs exactly one machine");
    }

    if (!c->sealedScript.empty() && !readSealedTargets(*c, why))
    {
        return false;
    }

    return any || refuse(why, "a command needs targets (all, machines or host_groups)");
}

bool readLicense(const Json& o, Command* c, std::string* why)
{
    if (!o.contains("accept_license"))
    {
        return true;
    }

    const Json& v = o["accept_license"];
    c->acceptLicense = v.asString();

    if (!v.isString() || !Field::line(c->acceptLicense, 120))
    {
        return refuse(why, "accept_license must be one line of at most 120 characters");
    }

    if (c->action != CommandAction::Install)
    {
        return refuse(why, "accept_license belongs to install");
    }

    return true;
}

Json stringArray(const std::vector<std::string>& items)
{
    Json a = Json::Array{};

    for (const std::string& s : items)
    {
        a.push(s);
    }

    return a;
}

// The "script" object of a run-script command. Every part is checked; one bad part rejects the whole command.
class ScriptReader
{
public:
    static bool read(const Json& o, Command* c, std::string* why)
    {
        const bool run = c->action == CommandAction::RunScript;

        if (!o.contains("script"))
        {
            return !run || refuse(why, "run-script needs a script");
        }

        if (!run)
        {
            return refuse(why, "script belongs to run-script");
        }

        const Json& s = o["script"];
        return s.contains("sealed") ? sealed(s, &c->sealedScript, why) : parts(s, &c->script, why);
    }

    static bool sealed(const Json& s, std::string* out,
                       std::string* why) // nothing in clear beside it: some would read it and others not
    {
        const auto letter =
            s.size() == 1 ? Crypto::fromBase64Up(s["sealed"].asString(), CommandCodec::kMaxSealedBytes) : std::nullopt;

        if (!letter || SealedLetter::readers(*letter) == 0)
        {
            return refuse(why, "script.sealed must be a sealed letter, and alone");
        }

        *out = *letter;
        return true;
    }

    static bool parts(const Json& s, Script* out, std::string* why)
    {
        if (!s.isObject())
        {
            return refuse(why, "script must be an object");
        }

        return interpreter(s, out, why) && body(s, out, why) && args(s["args"], &out->args, "script.args", why) &&
               timeout(s, out, why) && checks(s, out, why);
    }

    static bool absolutePath(std::string_view p)
    {
        if (!Field::line(p, 500))
        {
            return false;
        }

        const bool posix = p.front() == '/';
        const char drive = p.size() < 3 ? 0 : char(p[0] | 0x20);
        const bool windows = drive >= 'a' && drive <= 'z' && p[1] == ':' && (p[2] == '\\' || p[2] == '/');
        return (posix || windows) && !base::Text::contains(p, "/../") && !base::Text::contains(p, "\\..\\");
    }

private:
    static bool interpreter(const Json& s, Script* out, std::string* why)
    {
        out->interpreter = s["interpreter"].asString();

        const auto& known = Script::interpreters();
        if (std::find(known.begin(), known.end(), out->interpreter) == known.end())
        {
            return refuse(why, "unknown script interpreter");
        }

        return true;
    }

    static bool body(const Json& s, Script* out, std::string* why)
    {
        out->body = s["body"].asString();

        if (out->body.empty() || out->body.size() > Script::kMaxBody)
        {
            return refuse(why, "script body must be 1 to 48 KiB");
        }

        if (out->body.find('\0') != std::string::npos || base::Text::sanitizeUtf8(out->body) != out->body)
        {
            return refuse(why, "script body must be UTF-8 text");
        }

        if (const std::string bad = ScriptLanguages::mismatch(out->interpreter, out->body); !bad.empty())
        {
            return refuse(why, bad);
        }

        return true;
    }

    static bool args(const Json& v, std::vector<std::string>* out, const char* what, std::string* why)
    {
        if (v.isNull())
        {
            return true;
        }

        if (!v.isArray() || v.size() > Script::kMaxArgs)
        {
            return refuse(why, std::string(what) + " must be a list of at most 32");
        }

        for (const Json& e : v.array())
        {
            if (!e.isString() || !Field::line(e.asString(), 1000))
            {
                return refuse(why, std::string("invalid entry in ") + what);
            }

            out->push_back(e.asString());
        }

        return true;
    }

    static bool timeout(const Json& s, Script* out, std::string* why)
    {
        if (!s.contains("timeout_sec"))
        {
            return true;
        }

        const auto t = s["timeout_sec"].integer();

        if (!t || *t < 1 || *t > Script::kMaxTimeoutSec)
        {
            return refuse(why, "script.timeout_sec must be 1 to 14400");
        }

        out->timeoutSec = int(*t);
        return true;
    }

    static bool checks(const Json& s, Script* out, std::string* why)
    {
        const Json& v = s["checks"];

        if (v.isNull())
        {
            return true;
        }

        if (!v.isArray() || v.size() > Script::kMaxChecks)
        {
            return refuse(why, "script.checks must be a list of at most 16");
        }

        for (const Json& e : v.array())
        {
            ScriptCheck k;

            if (!check(e, &k, why))
            {
                return false;
            }

            const bool dup = std::any_of(out->checks.begin(), out->checks.end(),
                                         [&](const ScriptCheck& x)
                                         {
                                             return x.name == k.name;
                                         });
            if (dup)
            {
                return refuse(why, "duplicate check name");
            }

            out->checks.push_back(std::move(k));
        }

        return true;
    }

    static bool check(const Json& e, ScriptCheck* k, std::string* why)
    {
        if (!e.isObject())
        {
            return refuse(why, "a check must be an object");
        }

        k->name = e["name"].asString();

        if (!Field::name(k->name, 40))
        {
            return refuse(why, "invalid check name");
        }

        const auto kind = Script::kindFromName(e["kind"].asString());

        if (!kind)
        {
            return refuse(why, "unknown check kind");
        }

        k->kind = *kind;
        k->value = e["value"].asString();

        if (!e["value"].isString() || !checkValue(*k))
        {
            return refuse(why, "invalid value for check " + k->name);
        }

        if (e.contains("args") && k->kind != ScriptCheck::Kind::Program)
        {
            return refuse(why, "only a program check takes args");
        }

        return args(e["args"], &k->args, "check args", why);
    }

    static bool checkValue(const ScriptCheck& k)
    {
        std::int64_t n = 0;
        switch (k.kind)
        {
        case ScriptCheck::Kind::ExitCode:
            return base::Text::toInt64(k.value, &n) && n >= -2147483648LL && n <= 2147483647LL;
        case ScriptCheck::Kind::OutputContains:
            return Field::line(k.value, 200);
        case ScriptCheck::Kind::FileExists:
        case ScriptCheck::Kind::Program:
            return absolutePath(k.value);
        }

        return false;
    }
};

// The "fetch" object of a fetch command: name, url, sha256 and size, all required and all checked.
class FetchReader
{
public:
    static bool read(const Json& o, Command* c, std::string* why)
    {
        const bool fetch = c->action == CommandAction::Fetch;

        if (!o.contains("fetch"))
        {
            return !fetch || refuse(why, "fetch needs a file");
        }

        if (!fetch)
        {
            return refuse(why, "fetch belongs to the fetch action");
        }

        const Json& f = o["fetch"];

        if (!f.isObject())
        {
            return refuse(why, "fetch must be an object");
        }

        Fetch& out = c->fetch;
        out.name = f["name"].asString();
        out.url = f["url"].asString();
        out.sha256 = f["sha256"].asString();
        const auto size = f["size"].integer();

        if (!f["name"].isString() || !Fetch::validName(out.name))
        {
            return refuse(why, "fetch.name must be a plain file name");
        }

        if (!f["url"].isString() || !Fetch::validUrl(out.url))
        {
            return refuse(why, "fetch.url must be https (or http to this machine), without credentials");
        }

        if (!f["sha256"].isString() || out.sha256.size() != 64 || !Field::hex(out.sha256))
        {
            return refuse(why, "fetch.sha256 must be 64 lower-case hex digits");
        }

        if (!size || *size < 1 || *size > Fetch::kMaxSize)
        {
            return refuse(why, "fetch.size must be 1 byte to 64 GiB");
        }

        out.size = *size;
        return true;
    }
};

// The "netboot" list of a netboot command: required there (an empty list clears the profiles), refused elsewhere.
bool readNetboot(const Json& o, Command* c, std::string* why)
{
    const bool netboot = c->action == CommandAction::Netboot;

    if (!o.contains("netboot"))
    {
        return !netboot || refuse(why, "netboot needs its list of profiles");
    }

    if (!netboot)
    {
        return refuse(why, "netboot belongs to the netboot action");
    }

    return Netboot::read(o["netboot"], &c->netboot, why);
}

// The "packages" object of a packages command: required there, refused elsewhere.
bool readPackages(const Json& o, Command* c, std::string* why)
{
    const bool packages = c->action == CommandAction::Packages;

    if (!o.contains("packages"))
    {
        return !packages || refuse(why, "packages needs an op and its packages");
    }

    if (!packages)
    {
        return refuse(why, "packages belongs to the packages action");
    }

    return Packages::read(o["packages"], &c->packages, why);
}

// The "vms" list of a vm command: required there, refused elsewhere.
bool readVms(const Json& o, Command* c, std::string* why)
{
    const bool vm = c->action == CommandAction::Vm;

    if (!o.contains("vms"))
    {
        return !vm || refuse(why, "vm needs its list of virtual machines");
    }

    if (!vm)
    {
        return refuse(why, "vms belongs to the vm action");
    }

    return Vms::read(o["vms"], &c->vms, why);
}

// The "collect" object of a collect command: required there, refused elsewhere.
bool readCollect(const Json& o, Command* c, std::string* why)
{
    const bool collect = c->action == CommandAction::Collect;

    if (!o.contains("collect"))
    {
        return !collect || refuse(why, "collect needs its names and a key");
    }

    if (!collect)
    {
        return refuse(why, "collect belongs to the collect action");
    }

    return Collect::read(o["collect"], &c->collect, why);
}

// The "wake" object of a wake command: required there, refused elsewhere.
bool readWake(const Json& o, Command* c, std::string* why)
{
    const bool wake = c->action == CommandAction::Wake;

    if (!o.contains("wake"))
    {
        return !wake || refuse(why, "wake needs its hardware addresses");
    }

    if (!wake)
    {
        return refuse(why, "wake belongs to the wake action");
    }

    return Wake::read(o["wake"], &c->wake, why);
}

// The "message" object of a message command: required there, refused elsewhere.
bool readMessage(const Json& o, Command* c, std::string* why)
{
    const bool message = c->action == CommandAction::Message;

    if (!o.contains("message"))
    {
        return !message || refuse(why, "message needs a title and a text");
    }

    if (!message)
    {
        return refuse(why, "message belongs to the message action");
    }

    return UserMessage::read(o["message"], &c->message, why);
}

// The "local_account" object of a local-account command: required there, refused elsewhere.
bool readLocalAccount(const Json& o, Command* c, std::string* why)
{
    const bool account = c->action == CommandAction::LocalAccount;

    if (!o.contains("local_account"))
    {
        return !account || refuse(why, "local-account needs an account and what to do with it");
    }

    if (!account)
    {
        return refuse(why, "local_account belongs to the local-account action");
    }

    return AccountChange::read(o["local_account"], &c->localAccount, why);
}

// The "schedule" of a run-script command, which may have none; refused elsewhere.
bool readSchedule(const Json& o, Command* c, std::string* why)
{
    if (!o.contains("schedule"))
    {
        return true;
    }

    if (c->action != CommandAction::RunScript)
    {
        return refuse(why, "schedule belongs to run-script");
    }

    if (c->id.size() > TaskRun::kMaxTaskId)
    {
        return refuse(why, "the id of a scheduled command can have at most 47 characters");
    }

    TaskSchedule s;

    if (!TaskSchedule::read(o["schedule"], c->issued, &s, why))
    {
        return false;
    }

    c->schedule = std::move(s);
    return true;
}

// The "job" object of a job command: an op and the id of the command whose work it controls; nothing else.
bool readJob(const Json& o, Command* c, std::string* why)
{
    const bool job = c->action == CommandAction::Job;

    if (!o.contains("job"))
    {
        return !job || refuse(why, "job needs an op and a command");
    }

    if (!job)
    {
        return refuse(why, "job belongs to the job action");
    }

    const Json& j = o["job"];

    if (!j.isObject())
    {
        return refuse(why, "job must be an object");
    }

    for (const auto& [key, v] : j.object())
    {
        if (key != "op" && key != "command")
        {
            return refuse(why, "job: unknown field " + key);
        }
    }

    const auto op = JobControl::opFromName(j["op"].asString());

    if (!j["op"].isString() || !op)
    {
        return refuse(why, "job.op must be stop, pause or resume");
    }

    c->job.op = *op;
    c->job.command = j["command"].asString();

    if (!j["command"].isString() || !Field::name(c->job.command, 64))
    {
        return refuse(why, "job.command must be a command id");
    }

    return true;
}

// The "desktop" object of a desktop command, and likewise "macro", "terminal" and "manage", each
// required there and refused elsewhere. Who asks is never in it: that is whose signature it has.
bool readDesktop(const Json& o, Command* c, std::string* why)
{
    const bool desktop = c->action == CommandAction::Desktop, macro = c->action == CommandAction::Macro,
               terminal = c->action == CommandAction::Terminal, manage = c->action == CommandAction::Manage;

    if (o.contains("desktop") != desktop)
    {
        return refuse(why, desktop ? "desktop needs its grant" : "desktop belongs to the desktop action");
    }

    if (o.contains("macro") != macro)
    {
        return refuse(why, macro ? "macro needs its steps" : "macro belongs to the macro action");
    }

    if (o.contains("terminal") != terminal)
    {
        return refuse(why, terminal ? "terminal needs its grant" : "terminal belongs to the terminal action");
    }

    if (o.contains("manage") != manage)
    {
        return refuse(why, manage ? "manage needs its grant" : "manage belongs to the manage action");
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

Json fetchJson(const Fetch& f)
{
    Json o;
    return o.set("name", f.name).set("url", f.url).set("sha256", f.sha256).set("size", f.size);
}

Json scriptJson(const Script& s)
{
    Json checks = Json::Array{};

    for (const ScriptCheck& k : s.checks)
    {
        Json o;
        o.set("name", k.name).set("kind", Script::kindName(k.kind)).set("value", k.value);

        if (!k.args.empty())
        {
            o.set("args", stringArray(k.args));
        }

        checks.push(std::move(o));
    }

    Json o;
    o.set("interpreter", s.interpreter).set("body", s.body).set("timeout_sec", s.timeoutSec);

    if (!s.args.empty())
    {
        o.set("args", stringArray(s.args));
    }

    if (!s.checks.empty())
    {
        o.set("checks", std::move(checks));
    }

    return o;
}

bool readAction(const Json& o, Command* c, std::string* why)
{
    const auto a = CommandCodec::actionFromName(o["action"].asString());

    if (!a)
    {
        return refuse(why, "unknown action");
    }

    c->action = *a;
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
    if (*a == CommandAction::Restart && c->overrideWindow)
    {
        return refuse(why, "restart cannot override the window");
    }

    const bool needsProduct =
        *a == CommandAction::Install || *a == CommandAction::Rollback || *a == CommandAction::Uninstall;
    if (needsProduct && !Field::name(c->product, 100))
    {
        return refuse(why, "install, rollback and uninstall need a product");
    }

    if (*a == CommandAction::Install && !base::Version::parse(c->version))
    {
        return refuse(why, "install needs a semantic version");
    }

    return true;
}

bool readHeader(const Json& o, Command* c, std::string* why)
{
    const auto v = o["v"].integer();

    if (v != 1 && v != 2)
    {
        return refuse(why, "unsupported command version");
    }

    c->needsTwo = v == 2;
    c->id = o["id"].asString();

    if (!CommandCodec::validId(c->id) || !TaskRun::taskOf(c->id).empty())
    {
        return refuse(why, "invalid command id");
    }

    c->account = o["account"].asString();

    if (!Account::validId(c->account))
    {
        return refuse(why, "invalid account");
    }

    const auto serial = o["serial"].integer();

    if (!serial || *serial < 1 || *serial > (std::int64_t(1) << 53))
    {
        return refuse(why, "invalid serial");
    }

    c->serial = *serial;
    return true;
}

} // namespace

bool Command::unusuallyLong() const
{
    if (const SessionGrant* g = sessionGrant())
    {
        return g->minutes > SessionGrant::kUsualMinutes;
    }

    return action == CommandAction::LocalAccount && localAccount.op == AccountChange::Op::Admin &&
           (localAccount.minutes.value_or(0) == 0 || *localAccount.minutes > AccountChange::kUsualMinutes);
}

bool Command::targets(const std::string& machineId, const std::vector<std::string>& groups) const
{
    const auto has = [](const std::vector<std::string>& v, const std::string& x)
    {
        return std::find(v.begin(), v.end(), x) != v.end();
    };

    if (allMachines || has(machines, machineId))
    {
        return true;
    }

    return std::any_of(hostGroups.begin(), hostGroups.end(),
                       [&](const std::string& g)
                       {
                           return has(groups, g);
                       });
}

bool Fetch::validName(std::string_view name)
{
    const auto ok = [](char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '+' || c == '-';
    };

    return !name.empty() && name.size() <= 255 && name.front() != '.' && std::all_of(name.begin(), name.end(), ok);
}

// The manifest's rule for pinned downloads: https, or plain http to a mirror on this machine; a host, no credentials.
bool Fetch::validUrl(std::string_view url)
{
    if (url.size() > 2048 || !Field::line(url, 2048))
    {
        return false;
    }

    const auto u = base::Url::parse(url);

    if (!u || u->host().empty() || !u->userInfo().empty() || u->hasFragment())
    {
        return false;
    }

    const bool loopback =
        u->scheme() == "http" && (u->host() == "127.0.0.1" || u->host() == "localhost" || u->host() == "[::1]");
    return u->scheme() == "https" || loopback;
}

std::string JobControl::opName(Op op)
{
    for (const JobOpName& x : kJobOps)
    {
        if (x.op == op)
        {
            return x.name;
        }
    }

    return {};
}

std::optional<JobControl::Op> JobControl::opFromName(std::string_view name)
{
    for (const JobOpName& x : kJobOps)
    {
        if (name == x.name)
        {
            return x.op;
        }
    }

    return std::nullopt;
}

const std::vector<std::string>& Script::interpreters()
{
    return ScriptLanguages::ids();
}

bool Script::read(const Json& o, Script* out, std::string* why)
{
    Script s;

    if (!ScriptReader::parts(o, &s, why))
    {
        return false;
    }

    *out = std::move(s);
    return true;
}

Json Script::toJson(const Script& s)
{
    return scriptJson(s);
}

std::optional<bool> ScriptCheck::holds(bool ended, std::int64_t exitCode, std::string_view output,
                                       const std::function<bool(const std::string&)>& exists) const
{
    std::int64_t want = 0;
    switch (kind)
    {
    case Kind::ExitCode:
        return ended && base::Text::toInt64(value, &want) && want == exitCode;
    case Kind::OutputContains:
        return base::Text::contains(output, value);
    case Kind::FileExists:
        return exists(value);
    case Kind::Program:
        break;
    }

    return std::nullopt;
}

std::string Script::kindName(ScriptCheck::Kind k)
{
    for (const KindName& x : kKinds)
    {
        if (x.k == k)
        {
            return x.name;
        }
    }

    return {};
}

std::optional<ScriptCheck::Kind> Script::kindFromName(std::string_view name)
{
    for (const KindName& x : kKinds)
    {
        if (name == x.name)
        {
            return x.k;
        }
    }

    return std::nullopt;
}

bool CommandCodec::validId(std::string_view id)
{
    return Field::name(id, 64);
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

std::string CommandCodec::encode(const Command& c)
{
    Json o;
    o.set("v", c.needsTwo ? 2 : 1)
        .set("id", c.id)
        .set("account", c.account)
        .set("serial", c.serial)
        .set("issued", base::Time::toIso(c.issued))
        .set("expires", base::Time::toIso(c.expires))
        .set("action", actionName(c.action));

    if (!c.product.empty())
    {
        o.set("product", c.product);
    }

    if (!c.version.empty())
    {
        o.set("version", c.version);
    }

    if (c.overrideWindow)
    {
        o.set("override_window", true);
    }

    if (!c.acceptLicense.empty())
    {
        o.set("accept_license", c.acceptLicense);
    }

    if (c.action == CommandAction::RunScript)
    {
        o.set("script",
              c.sealedScript.empty() ? scriptJson(c.script) : Json().set("sealed", Crypto::toBase64(c.sealedScript)));
    }

    if (c.schedule)
    {
        o.set("schedule", TaskSchedule::toJson(*c.schedule));
    }

    if (c.action == CommandAction::Message)
    {
        o.set("message", UserMessage::toJson(c.message));
    }

    if (c.action == CommandAction::LocalAccount)
    {
        o.set("local_account", AccountChange::toJson(c.localAccount));
    }

    if (c.action == CommandAction::Fetch)
    {
        o.set("fetch", fetchJson(c.fetch));
    }

    if (c.action == CommandAction::Netboot)
    {
        o.set("netboot", Netboot::toJson(c.netboot));
    }

    if (c.action == CommandAction::Packages)
    {
        o.set("packages", Packages::toJson(c.packages));
    }

    if (c.action == CommandAction::Collect)
    {
        o.set("collect", Collect::toJson(c.collect));
    }

    if (c.action == CommandAction::Wake)
    {
        o.set("wake", Wake::toJson(c.wake));
    }

    if (c.action == CommandAction::Vm)
    {
        o.set("vms", Vms::toJson(c.vms));
    }

    if (c.action == CommandAction::Job)
    {
        o.set("job", Json().set("op", JobControl::opName(c.job.op)).set("command", c.job.command));
    }

    if (c.action == CommandAction::Desktop)
    {
        o.set("desktop", DesktopGrant::toJson(c.desktop));
    }

    if (c.action == CommandAction::Terminal)
    {
        o.set("terminal", TerminalGrant::toJson(c.terminal));
    }

    if (c.action == CommandAction::Manage)
    {
        o.set("manage", ManageGrant::toJson(c.manage));
    }

    if (c.action == CommandAction::Macro)
    {
        o.set("macro", Macro::toJson(c.macro));
    }

    if (c.allMachines)
    {
        o.set("all", true);
    }

    if (!c.machines.empty())
    {
        o.set("machines", stringArray(c.machines));
    }

    if (!c.hostGroups.empty())
    {
        o.set("host_groups", stringArray(c.hostGroups));
    }

    return o.dump();
}

std::optional<Command> CommandCodec::decode(std::string_view json, std::string* why)
{
    if (json.size() > kMaxSealedBytes)
    {
        refuse(why, "command too large");
        return std::nullopt;
    }

    const auto o = Json::parse(json);

    if (!o || !o->isObject())
    {
        refuse(why, "command is not a JSON object");
        return std::nullopt;
    }

    Command c;

    if (!readHeader(*o, &c, why) || !readTimes(*o, &c, why) || !readAction(*o, &c, why) || !readTargets(*o, &c, why))
    {
        return std::nullopt;
    }

    if (json.size() > (c.sealedScript.empty() ? limitFor(c.action) : kMaxSealedBytes))
    {
        refuse(why, "command too large");
        return std::nullopt;
    }

    return c;
}

} // namespace updraft::fleet
