#include "updraft/fleet/Packages.h"

#include <algorithm>
#include <set>

namespace updraft::fleet {

using base::Json;

namespace {

struct OpName { Packages::Op op; const char *name; };
const OpName kOps[] = {{Packages::Op::Install, "install"}, {Packages::Op::Remove, "remove"}, {Packages::Op::Refresh, "refresh"},
                       {Packages::Op::Upgrade, "upgrade"}};

bool reject(std::string *why, const std::string &msg) { if (why) *why = msg; return false; }

bool alnum(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }

bool wordOf(std::string_view s, std::size_t max, std::string_view extra)
{
    if (s.empty() || s.size() > max || !alnum(s.front())) return false;
    return std::all_of(s.begin(), s.end(), [&](char c) { return alnum(c) || extra.find(c) != std::string_view::npos; });
}

} // namespace

// apt reads a trailing - in an install as "remove this", past the owner's remove setting: no name ends in one.
bool Packages::validName(std::string_view name) { return wordOf(name, kMaxName, "+._-") && name.back() != '-'; }
bool Packages::validVersion(std::string_view version) { return wordOf(version, kMaxVersion, "+._-:~"); }

std::string Packages::opName(Op op)
{
    for (const auto &e : kOps)
        if (e.op == op) return e.name;
    return {};
}

std::optional<Packages::Op> Packages::opFromName(std::string_view name)
{
    for (const auto &e : kOps)
        if (name == e.name) return e.op;
    return std::nullopt;
}

Json Packages::toJson(const Packages &p)
{
    Json list = Json::Array{};
    for (const PackageRef &r : p.packages) {
        Json o;
        o.set("name", r.name);
        if (!r.version.empty()) o.set("version", r.version);
        list.push(std::move(o));
    }
    Json o;
    return o.set("op", opName(p.op)).set("packages", list);
}

bool Packages::read(const Json &o, Packages *out, std::string *why)
{
    if (!o.isObject()) return reject(why, "packages must be an object");
    const auto op = opFromName(o["op"].asString());
    if (!o["op"].isString() || !op) return reject(why, "packages.op must be install, remove, refresh or upgrade");
    const Json &list = o["packages"];
    if (!list.isArray() || list.size() > kMaxPackages) return reject(why, "packages.packages must list at most 64 packages");
    if (takesNames(*op) == list.array().empty()) return reject(why, takesNames(*op) ? "name the packages to " + opName(*op) : opName(*op) + " takes no packages");
    Packages p;
    p.op = *op;
    std::set<std::string> seen;
    for (const Json &e : list.array()) {
        PackageRef r{e["name"].asString(), e["version"].asString()};
        if (!e.isObject() || !e["name"].isString() || !validName(r.name)) return reject(why, "a package name must be a letter or digit, then letters, digits and + . _ -, not ending in -");
        if (e.contains("version") && (!e["version"].isString() || !validVersion(r.version))) return reject(why, r.name + ": the version must be plain text (letters, digits, + . _ - : ~)");
        if (*op == Op::Remove && !r.version.empty()) return reject(why, r.name + ": remove takes no version");
        if (!seen.insert(r.name).second) return reject(why, "packages names " + r.name + " twice");
        p.packages.push_back(std::move(r));
    }
    *out = std::move(p);
    return true;
}

} // namespace updraft::fleet
