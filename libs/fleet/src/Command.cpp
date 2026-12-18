#include "updraft/fleet/Command.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"

#include <algorithm>

namespace updraft::fleet {

using base::Json;

namespace {

struct ActionName { CommandAction a; const char *name; };
const ActionName kActions[] = {
    {CommandAction::CheckNow, "check-now"}, {CommandAction::Pause, "pause"}, {CommandAction::Resume, "resume"},
    {CommandAction::Install, "install"}, {CommandAction::Rollback, "rollback"},
};

// Field rules. Each accepts the whole string or nothing (no trailing newline slips through).
class Field {
public:
    static bool hex(std::string_view s) { return span(s, 8, 64) && all(s, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }); }
    static bool name(std::string_view s, std::size_t max) { return span(s, 1, max) && all(s, nameChar); }
    // One line: no control characters, at most `max` UTF-16 units (what a QString would count).
    static bool line(std::string_view s, std::size_t max)
    {
        const std::size_t n = base::Text::utf16Length(s);
        return n >= 1 && n <= max && all(s, [](char c) { return static_cast<unsigned char>(c) >= 0x20; });
    }

private:
    static bool span(std::string_view s, std::size_t lo, std::size_t hi) { return s.size() >= lo && s.size() <= hi; }
    template <typename P> static bool all(std::string_view s, P p) { return std::all_of(s.begin(), s.end(), p); }
    static bool nameChar(char c)
    {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
    }
};

bool reject(std::string *why, const std::string &msg) { if (why) *why = msg; return false; }

template <typename Valid>
bool readList(const Json &o, const char *key, Valid valid, std::size_t maxCount, std::vector<std::string> *out, std::string *why)
{
    if (!o.contains(key)) return true;
    const Json &v = o[key];
    if (!v.isArray() || v.size() > maxCount) return reject(why, std::string(key) + " must be a short list");
    for (const Json &e : v.array()) {
        if (!e.isString() || !valid(e.asString())) return reject(why, std::string("invalid entry in ") + key);
        out->push_back(e.asString());
    }
    return true;
}

bool readTimes(const Json &o, Command *c, std::string *why)
{
    const auto issued = base::Time::parseIso(o["issued"].asString());
    const auto expires = base::Time::parseIso(o["expires"].asString());
    if (!issued || !expires) return reject(why, "issued and expires must be ISO dates");
    c->issued = *issued;
    c->expires = *expires;
    if (c->expires <= c->issued) return reject(why, "expires must be after issued");
    return true;
}

bool readTargets(const Json &o, Command *c, std::string *why)
{
    c->allMachines = o["all"].asBool(false);
    if (!readList(o, "machines", Field::hex, 1000, &c->machines, why)) return false;
    if (!readList(o, "host_groups", [](std::string_view g) { return Field::name(g, 40); }, 20, &c->hostGroups, why)) return false;
    const bool any = c->allMachines || !c->machines.empty() || !c->hostGroups.empty();
    return any || reject(why, "a command needs targets (all, machines or host_groups)");
}

bool readLicense(const Json &o, Command *c, std::string *why)
{
    if (!o.contains("accept_license")) return true;
    const Json &v = o["accept_license"];
    c->acceptLicense = v.asString();
    if (!v.isString() || !Field::line(c->acceptLicense, 120)) return reject(why, "accept_license must be one line of at most 120 characters");
    if (c->action != CommandAction::Install) return reject(why, "accept_license belongs to install");
    return true;
}

bool readAction(const Json &o, Command *c, std::string *why)
{
    const auto a = CommandCodec::actionFromName(o["action"].asString());
    if (!a) return reject(why, "unknown action");
    c->action = *a;
    c->product = o["product"].asString();
    c->version = o["version"].asString();
    c->overrideWindow = o["override_window"].asBool(false);
    if (!readLicense(o, c, why)) return false;
    const bool needsProduct = *a == CommandAction::Install || *a == CommandAction::Rollback;
    if (needsProduct && !Field::name(c->product, 100)) return reject(why, "install and rollback need a product");
    if (*a == CommandAction::Install && !base::Version::parse(c->version)) return reject(why, "install needs a semantic version");
    return true;
}

bool readHeader(const Json &o, Command *c, std::string *why)
{
    if (o["v"].integer() != 1) return reject(why, "unsupported command version");
    c->id = o["id"].asString();
    if (!Field::name(c->id, 64)) return reject(why, "invalid command id");
    const auto serial = o["serial"].integer();
    if (!serial || *serial < 1 || *serial > (std::int64_t(1) << 53)) return reject(why, "invalid serial");
    c->serial = *serial;
    return true;
}

Json stringArray(const std::vector<std::string> &items)
{
    Json a = Json::Array{};
    for (const std::string &s : items) a.push(s);
    return a;
}

} // namespace

bool Command::targets(const std::string &machineId, const std::vector<std::string> &groups) const
{
    const auto has = [](const std::vector<std::string> &v, const std::string &x) { return std::find(v.begin(), v.end(), x) != v.end(); };
    if (allMachines || has(machines, machineId)) return true;
    return std::any_of(hostGroups.begin(), hostGroups.end(), [&](const std::string &g) { return has(groups, g); });
}

std::string CommandCodec::actionName(CommandAction a)
{
    for (const ActionName &x : kActions) if (x.a == a) return x.name;
    return {};
}

std::optional<CommandAction> CommandCodec::actionFromName(std::string_view name)
{
    for (const ActionName &x : kActions) if (name == x.name) return x.a;
    return std::nullopt;
}

std::string CommandCodec::encode(const Command &c)
{
    Json o;
    o.set("v", 1).set("id", c.id).set("serial", c.serial).set("issued", base::Time::toIso(c.issued)).set("expires", base::Time::toIso(c.expires))
        .set("action", actionName(c.action));
    if (!c.product.empty()) o.set("product", c.product);
    if (!c.version.empty()) o.set("version", c.version);
    if (c.overrideWindow) o.set("override_window", true);
    if (!c.acceptLicense.empty()) o.set("accept_license", c.acceptLicense);
    if (c.allMachines) o.set("all", true);
    if (!c.machines.empty()) o.set("machines", stringArray(c.machines));
    if (!c.hostGroups.empty()) o.set("host_groups", stringArray(c.hostGroups));
    return o.dump();
}

std::optional<Command> CommandCodec::decode(std::string_view json, std::string *why)
{
    if (json.size() > kMaxPayloadBytes) { reject(why, "command too large"); return std::nullopt; }
    const auto o = Json::parse(json);
    if (!o || !o->isObject()) { reject(why, "command is not a JSON object"); return std::nullopt; }
    Command c;
    if (!readHeader(*o, &c, why) || !readTimes(*o, &c, why) || !readAction(*o, &c, why) || !readTargets(*o, &c, why)) return std::nullopt;
    return c;
}

} // namespace updraft::fleet
