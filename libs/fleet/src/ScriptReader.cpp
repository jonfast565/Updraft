#include "ScriptReader.h"

#include "CommandField.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/Script.h"
#include "updraft/fleet/ScriptCheck.h"
#include "updraft/model/SealedLetter.h"
#include "updraft/script_text/ScriptLanguages.h"

#include <algorithm>
#include <cctype>

namespace updraft::fleet
{

bool ScriptReader::read(const base::Json& o, Command* c, std::string* why)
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

    const base::Json& script = o["script"];

    return script.contains("sealed") ? sealed(script, &c->sealedScript, why) : parts(script, &c->script, why);
}

bool ScriptReader::sealed(const base::Json& s, std::string* out, std::string* why)
{
    const auto letter = s.size() == 1
                            ? base::Crypto::fromBase64Up(s["sealed"].asString(), CommandCodec::kMaxSealedBytes)
                            : std::nullopt;

    if (!letter || SealedLetter::readers(*letter) == 0)
    {
        return refuse(why, "script.sealed must be a sealed letter, and alone");
    }

    *out = *letter;

    return true;
}

bool ScriptReader::parts(const base::Json& s, Script* out, std::string* why)
{
    if (!s.isObject())
    {
        return refuse(why, "script must be an object");
    }

    return interpreter(s, out, why) && body(s, out, why) && args(s["args"], &out->args, "script.args", why) &&
           timeout(s, out, why) && checks(s, out, why);
}

bool ScriptReader::absolutePath(std::string_view p)
{
    if (!CommandField::line(p, 500))
    {
        return false;
    }

    const bool posix = p.front() == '/';
    const char drive = p.size() < 3 ? 0 : char(p[0] | 0x20);
    const bool windows = drive >= 'a' && drive <= 'z' && p[1] == ':' && (p[2] == '\\' || p[2] == '/');

    return (posix || windows) && !base::Text::contains(p, "/../") && !base::Text::contains(p, "\\..\\");
}

bool ScriptReader::interpreter(const base::Json& s, Script* out, std::string* why)
{
    out->interpreter = s["interpreter"].asString();

    const auto& known = Script::interpreters();
    if (std::find(known.begin(), known.end(), out->interpreter) == known.end())
    {
        return refuse(why, "unknown script interpreter");
    }

    return true;
}

bool ScriptReader::body(const base::Json& s, Script* out, std::string* why)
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

bool ScriptReader::args(const base::Json& v, std::vector<std::string>* out, const char* what, std::string* why)
{
    if (v.isNull())
    {
        return true;
    }

    if (!v.isArray() || v.size() > Script::kMaxArgs)
    {
        return refuse(why, std::string(what) + " must be a list of at most 32");
    }

    for (const base::Json& e : v.array())
    {
        if (!e.isString() || !CommandField::line(e.asString(), 1000))
        {
            return refuse(why, std::string("invalid entry in ") + what);
        }

        out->push_back(e.asString());
    }

    return true;
}

bool ScriptReader::timeout(const base::Json& s, Script* out, std::string* why)
{
    if (!s.contains("timeout_sec"))
    {
        return true;
    }

    const auto timeoutSec = s["timeout_sec"].integer();

    if (!timeoutSec || *timeoutSec < 1 || *timeoutSec > Script::kMaxTimeoutSec)
    {
        return refuse(why, "script.timeout_sec must be 1 to 14400");
    }

    out->timeoutSec = int(*timeoutSec);
    return true;
}

bool ScriptReader::checks(const base::Json& s, Script* out, std::string* why)
{
    const base::Json& checks = s["checks"];

    if (checks.isNull())
    {
        return true;
    }

    if (!checks.isArray() || checks.size() > Script::kMaxChecks)
    {
        return refuse(why, "script.checks must be a list of at most 16");
    }

    for (const base::Json& e : checks.array())
    {
        ScriptCheck scriptCheck;

        if (!check(e, &scriptCheck, why))
        {
            return false;
        }

        const auto hasName = [&](const ScriptCheck& x)
        {
            return x.name == scriptCheck.name;
        };

        const bool dup = std::any_of(out->checks.begin(), out->checks.end(), hasName);
        if (dup)
        {
            return refuse(why, "duplicate check name");
        }

        out->checks.push_back(std::move(scriptCheck));
    }

    return true;
}

bool ScriptReader::check(const base::Json& e, ScriptCheck* k, std::string* why)
{
    if (!e.isObject())
    {
        return refuse(why, "a check must be an object");
    }

    k->name = e["name"].asString();

    if (!CommandField::name(k->name, 40))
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

bool ScriptReader::checkValue(const ScriptCheck& k)
{
    std::int64_t n = 0;
    switch (k.kind)
    {
    case ScriptCheck::Kind::ExitCode:
        return base::Text::toInt64(k.value, &n) && n >= -2147483648LL && n <= 2147483647LL;
    case ScriptCheck::Kind::OutputContains:
        return CommandField::line(k.value, 200);
    case ScriptCheck::Kind::FileExists:
    case ScriptCheck::Kind::Program:
        return absolutePath(k.value);
    }

    return false;
}

} // namespace updraft::fleet
