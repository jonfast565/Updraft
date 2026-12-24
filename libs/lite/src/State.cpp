#include "updraft/lite/State.h"

#include "updraft/base/Json.h"
#include "updraft/lite/Files.h"
#include "updraft/model/KeyChain.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace updraft::lite {

using base::Json;
using base::Version;

namespace {

constexpr std::pair<Attempt::Result, std::string_view> kResults[] = {
    {Attempt::Result::None, "none"},           {Attempt::Result::Started, "started"}, {Attempt::Result::Opened, "opened"},
    {Attempt::Result::Installed, "installed"}, {Attempt::Result::Failed, "failed"},
};

class ProductReader {
public:
    static std::optional<ProductState> read(const Json &o)
    {
        ProductState p;
        if (!o.isObject() || !version(o["installed"], &p.installed) || !time(o["restart_asked"], &p.restartAsked) || !choices(o, &p)) return std::nullopt;
        if (!o.contains("last")) return p;
        const auto last = attempt(o["last"]);
        if (!last) return std::nullopt;
        p.last = *last;
        return p;
    }
    static std::optional<Attempt> attempt(const Json &l)
    {
        const auto result = Attempt::fromName(l["result"].asString());
        std::optional<Version> v;
        std::optional<base::TimePoint> at;
        if (!result || !version(l["version"], &v) || !v || !time(l["at"], &at) || !at || !l["message"].isString()) return std::nullopt;
        return Attempt{*result, *v, *at, l["message"].asString()};
    }
    static Json write(const ProductState &p)
    {
        Json o = Json::Object{};
        if (p.installed) o.set("installed", p.installed->toString());
        if (p.restartAsked) o.set("restart_asked", base::Time::toIso(*p.restartAsked));
        writeChoices(p, &o);
        if (p.last.result == Attempt::Result::None) return o;
        o.set("last", write(p.last));
        return o;
    }
    static Json write(const Attempt &a)
    {
        return Json().set("result", Attempt::name(a.result)).set("version", a.version.toString()).set("at", base::Time::toIso(a.at)).set("message", a.message);
    }

private:
    static bool choices(const Json &o, ProductState *p)
    {
        if (!version(o["previous"], &p->previous) || !version(o["skipped"], &p->skipped) || !version(o["offered"], &p->offered) || !time(o["since"], &p->since)) return false;
        p->channel = o["channel"].asString();
        if (p->channel.size() > 80 || (!o["channel"].isNull() && p->channel.empty())) return false;
        if (!o.contains("later")) return true;
        std::optional<Version> v;
        Later later;
        if (!version(o["later"]["version"], &v) || !v || !time(o["later"]["at"], &later.at)) return false;
        later.version = *v;
        p->later = later;
        return true;
    }
    static void writeChoices(const ProductState &p, Json *o)
    {
        if (p.previous) o->set("previous", p.previous->toString());
        if (p.skipped) o->set("skipped", p.skipped->toString());
        if (p.offered) o->set("offered", p.offered->toString());
        if (p.since) o->set("since", base::Time::toIso(*p.since));
        if (!p.channel.empty()) o->set("channel", p.channel);
        if (!p.later) return;
        Json later = Json().set("version", p.later->version.toString());
        if (p.later->at) later.set("at", base::Time::toIso(*p.later->at));
        o->set("later", std::move(later));
    }
    static bool version(const Json &v, std::optional<Version> *out)
    {
        if (v.isNull()) return true;
        *out = Version::parse(v.asString());
        return out->has_value();
    }
    static bool time(const Json &v, std::optional<base::TimePoint> *out)
    {
        if (v.isNull()) return true;
        *out = base::Time::parseIso(v.asString());
        return out->has_value();
    }
};

} // namespace

std::string Attempt::name(Result r)
{
    const auto it = std::find_if(std::begin(kResults), std::end(kResults), [r](const auto &e) { return e.first == r; });
    return std::string(it->second);
}

std::optional<Attempt::Result> Attempt::fromName(std::string_view name)
{
    const auto it = std::find_if(std::begin(kResults), std::end(kResults), [name](const auto &e) { return e.second == name; });
    return it == std::end(kResults) ? std::nullopt : std::optional<Result>(it->first);
}

void State::ended(const std::string &product, const Attempt &attempt)
{
    history.push_back({product, attempt});
    if (history.size() > kMaxHistory) history.erase(history.begin());
}

std::string State::toJson() const
{
    Json list = Json::Object{};
    for (const auto &[name, p] : products) list.set(name, ProductReader::write(p));
    Json o;
    o.set("format", 1).set("products", std::move(list));
    Json past = Json::Array{};
    for (const Past &h : history) past.push(ProductReader::write(h.attempt).set("product", h.product));
    if (!history.empty()) o.set("history", std::move(past));
    if (paused) o.set("paused", true);
    if (!machine.empty()) o.set("machine", machine);
    if (!keys.empty()) o.set("keys", Json::parse(keys).value_or(Json()));
    if (policySerial >= 0) o.set("policy", Json().set("serial", policySerial).set("sha256", policySha256));
    return o.dump(2) + "\n";
}

std::optional<State> State::fromJson(std::string_view json, std::string *error)
{
    const auto fail = [error](const std::string &m) { *error = m; return std::nullopt; };
    std::string why;
    const auto doc = json.size() > kMaxBytes ? std::nullopt : Json::parse(json, &why);
    if (!doc || !doc->isObject()) return fail("not valid JSON " + why);
    if ((*doc)["format"].integer() != 1) return fail("written by another version");
    if (!(*doc)["products"].isObject()) return fail("products are missing");
    State s;
    if (doc->contains("policy")) {
        const auto serial = (*doc)["policy"]["serial"].integer();
        s.policySha256 = (*doc)["policy"]["sha256"].asString();
        if (!serial || *serial < 0 || s.policySha256.size() != 64) return fail("the policy record is damaged");
        s.policySerial = *serial;
    }
    for (const auto &[name, value] : (*doc)["products"].object()) {
        const auto p = ProductReader::read(value);
        if (!p) return fail("the record of " + name + " is damaged");
        s.products[name] = *p;
    }
    if (doc->contains("keys")) {
        if (!KeyFile::parse((*doc)["keys"]["keys"].dump(), nullptr)) return fail("the record of trusted keys is damaged");
        s.keys = (*doc)["keys"].dump();
    }
    if (!(*doc)["paused"].isNull() && !(*doc)["paused"].isBool()) return fail("the record of the pause is damaged");
    s.paused = (*doc)["paused"].asBool(false);
    s.machine = (*doc)["machine"].asString();
    if (s.machine.size() > 64) return fail("the machine ID is too long");
    for (const Json &h : (*doc)["history"].array()) {   // only to look at: a damaged line is left out
        const auto a = ProductReader::attempt(h);
        if (a && h["product"].isString() && s.history.size() < kMaxHistory) s.history.push_back({h["product"].asString(), *a});
    }
    return s;
}

StateFile::StateFile(Host &host, std::string folder) : m_host(host), m_folder(std::move(folder)) {}

std::string StateFile::path(std::string_view name) const { return m_host.paths().join(m_folder, name); }

// state.new is only read when the machine stopped between the two renames, so state.jsn is gone: it was complete by then.
std::optional<State> StateFile::load(std::string *why) const
{
    bool any = false;
    std::string damage;
    for (const char *name : {"state.jsn", "state.new", "state.bak"}) {
        if (!Files::exists(m_host, path(name))) continue;
        any = true;
        std::string error;
        const auto bytes = Files::read(m_host, path(name), State::kMaxBytes, &error);
        if (auto s = bytes ? State::fromJson(*bytes, &error) : std::nullopt) return s;
        damage = path(name) + ": " + error;
    }
    if (!any) return State{};
    *why = "The record of earlier updates is damaged (" + damage + ")";
    return std::nullopt;
}

bool StateFile::save(const State &state, std::string *why) const
{
    const std::string current = path("state.jsn"), next = path("state.new"), backup = path("state.bak");
    const std::string json = state.toJson();
    if (!State::fromJson(json, why)) return false;   // what could not be read again never replaces what can
    if (!Files::write(m_host, next, json, why)) return false;
    if (Files::exists(m_host, current)) {
        m_host.remove(backup);
        if (!m_host.rename(current, backup)) { *why = "cannot write " + backup; return false; }
    }
    if (!m_host.rename(next, current)) { *why = "cannot write " + current; return false; }
    return true;
}

} // namespace updraft::lite
