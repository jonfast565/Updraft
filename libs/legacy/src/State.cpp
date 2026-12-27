#include "updraft/legacy/State.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/model/AssignedSoftware.h"
#include "updraft/model/HelpRequest.h"
#include "updraft/model/MachineKey.h"
#include "updraft/legacy/Files.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace updraft::legacy
{

using base::Json;
using base::Version;

namespace
{

constexpr std::pair<Attempt::Result, std::string_view> kResults[] =
{
    {
        Attempt::Result::None,
        "none"
    },
    {
        Attempt::Result::Started,
        "started"
    },
    {
        Attempt::Result::Opened,
        "opened"
    },
    {
        Attempt::Result::Installed,
        "installed"
    },
    {
        Attempt::Result::Failed,
        "failed"
    },
    {
        Attempt::Result::Removed,
        "removed"
    },
};

class ProductReader
{
public:
    static std::optional<ProductState> read(const Json& o)
    {
        ProductState p;

        if (!o.isObject() || !version(o["installed"], &p.installed) || !time(o["installed_at"], &p.installedAt) ||
            !time(o["restart_asked"], &p.restartAsked) || !choices(o, &p))
        {
            return std::nullopt;
        }

        p.installer = o["installer"].asString();
        p.removing = o["removing"].asBool(false);

        if (!o.contains("last"))
        {
            return p;
        }

        const auto last = attempt(o["last"]);

        if (!last)
        {
            return std::nullopt;
        }

        p.last = *last;
        return p;
    }

    static std::optional<Attempt> attempt(const Json& l)
    {
        const auto result = Attempt::fromName(l["result"].asString());
        std::optional<Version> v;
        std::optional<base::TimePoint> at;

        if (!result || !version(l["version"], &v) || !v || !time(l["at"], &at) || !at || !l["message"].isString())
        {
            return std::nullopt;
        }

        return Attempt
        {
            *result,
            *v,
            *at,
            l["message"].asString()
        };
    }

    static Json write(const ProductState& p)
    {
        Json o = Json::Object{};

        if (p.installed)
        {
            o.set("installed", p.installed->toString());
        }

        if (p.installedAt)
        {
            o.set("installed_at", base::Time::toIso(*p.installedAt));
        }

        if (p.restartAsked)
        {
            o.set("restart_asked", base::Time::toIso(*p.restartAsked));
        }

        writeChoices(p, &o);

        if (!p.installer.empty())
        {
            o.set("installer", p.installer);
        }

        if (p.removing)
        {
            o.set("removing", true);
        }

        if (p.last.result == Attempt::Result::None)
        {
            return o;
        }

        o.set("last", write(p.last));
        return o;
    }

    static Json write(const Attempt& a)
    {
        return Json()
            .set("result", Attempt::name(a.result))
            .set("version", a.version.toString())
            .set("at", base::Time::toIso(a.at))
            .set("message", a.message);
    }

private:
    static bool choices(const Json& o, ProductState* p)
    {
        if (!version(o["previous"], &p->previous) || !version(o["skipped"], &p->skipped) ||
            !version(o["offered"], &p->offered) || !time(o["since"], &p->since))
        {
            return false;
        }

        p->channel = o["channel"].asString();

        if (p->channel.size() > 80 || (!o["channel"].isNull() && p->channel.empty()))
        {
            return false;
        }

        if (!o.contains("later"))
        {
            return true;
        }

        std::optional<Version> v;
        Later later;

        if (!version(o["later"]["version"], &v) || !v || !time(o["later"]["at"], &later.at))
        {
            return false;
        }

        later.version = *v;
        p->later = later;
        return true;
    }

    static void writeChoices(const ProductState& p, Json* o)
    {
        if (p.previous)
        {
            o->set("previous", p.previous->toString());
        }

        if (p.skipped)
        {
            o->set("skipped", p.skipped->toString());
        }

        if (p.offered)
        {
            o->set("offered", p.offered->toString());
        }

        if (p.since)
        {
            o->set("since", base::Time::toIso(*p.since));
        }

        if (!p.channel.empty())
        {
            o->set("channel", p.channel);
        }

        if (!p.later)
        {
            return;
        }

        Json later = Json().set("version", p.later->version.toString());

        if (p.later->at)
        {
            later.set("at", base::Time::toIso(*p.later->at));
        }

        o->set("later", std::move(later));
    }

    static bool version(const Json& v, std::optional<Version>* out)
    {
        if (v.isNull())
        {
            return true;
        }

        *out = Version::parse(v.asString());
        return out->has_value();
    }

    static bool time(const Json& v, std::optional<base::TimePoint>* out)
    {
        if (v.isNull())
        {
            return true;
        }

        *out = base::Time::parseIso(v.asString());
        return out->has_value();
    }
};

// A damaged one is none: the computer joins again, and its updates go on.
class MemberReader
{
public:
    static Json write(const State::Member& m)
    {
        Json o = Json()
                     .set("machine", m.machine)
                     .set("realm", m.realm)
                     .set("code", m.code)
                     .set("made", base::Time::toIso(m.made))
                     .set("counter", m.counter)
                     .set("run", m.run);

        if (!m.key.empty())
        {
            o.set("key", base::Crypto::toBase64(m.key));
        }

        if (!m.before.empty())
        {
            o.set("before", base::Crypto::toBase64(m.before));
        }

        if (!m.next.empty())
        {
            o.set("next", base::Crypto::toBase64(m.next));
        }

        return o;
    }

    static State::Member read(const Json& o)
    {
        const auto secret = [&o](const char* name)
        {
            return base::Crypto::fromBase64(o[name].asString(), base::Crypto::kSecretKeyBytes).value_or("");
        };

        const auto made = base::Time::parseIso(o["made"].asString());

        if (!made || !MachineKey::validId(o["machine"].asString()) || !o["counter"].integer())
        {
            return {};
        }

        return
        {
            o["machine"].asString(), o["realm"].asString(), secret("key"), secret("next"), o["code"].asString(), *made,
            *o["counter"].integer(), secret("before"), o["run"].asString()
        };
    }
};

class CommandsReader
{
public:
    static Json write(const State::Commands& c)
    {
        Json open = Json::Array{};

        for (const std::string& id : c.open)
        {
            open.push(id);
        }

        return Json()
            .set("used", fleet::SerialsJson::of(c.used))
            .set("used_cosigned", fleet::SerialsJson::of(c.usedByTwo))
            .set("open", std::move(open))
            .set("last", c.last)
            .set("replacing", c.replacing)
            .set("replacing_with", c.replacingWith);
    }

    // Damaged, it is the whole record that is: a command must not run twice.
    static std::optional<State::Commands> read(const Json& o)
    {
        const auto used = fleet::SerialsJson::read(o["used"]),
                   byTwoPeople = fleet::SerialsJson::read(o["used_cosigned"]);

        if (!used || !byTwoPeople)
        {
            return std::nullopt;
        }

        State::Commands c
        {
            *used,
            *byTwoPeople,
            {},
            o["last"].asString(),
            o["replacing"].asString(),
            o["replacing_with"].asString()
        };

        for (const Json& id : o["open"].array())
        {
            if (fleet::CommandCodec::validId(id.asString()))
            {
                c.open.push_back(id.asString());
            }
        }

        return c;
    }
};

class MessagesReader
{
public:
    static Json write(const std::vector<State::Message>& all)
    {
        Json out = Json::Array{};

        for (const State::Message& m : all)
        {
            out.push(Json()
                         .set("id", m.id)
                         .set("by", m.by)
                         .set("title", m.title)
                         .set("text", m.text)
                         .set("expires", base::Time::toIso(m.expires)));
        }

        return out;
    }

    // A damaged one is left out: nothing depends on it.
    static std::vector<State::Message> read(const Json& all)
    {
        std::vector<State::Message> out;

        for (const Json& o : all.array())
        {
            const auto expires = base::Time::parseIso(o["expires"].asString());
            if (expires && fleet::CommandCodec::validId(o["id"].asString()) && out.size() < State::kMaxMessages)
            {
                out.push_back(
                    { o["id"].asString(), o["by"].asString(), o["title"].asString(), o["text"].asString(), *expires });
            }
        }

        return out;
    }
};

class SoftwareReader
{
public:
    static void write(const State& s, Json* o)
    {
        if (const std::string c = s.catalogues.toJson(); !c.empty())
        {
            o->set("catalogues", *Json::parse(c));
        }

        if (const std::string g = s.grants.toJson(); !g.empty())
        {
            o->set("grants", *Json::parse(g));
        }

        Json good = Json::Array{}, chosen = Json::Object{}, asked = Json::Object{};

        for (const std::string& hash : s.checked.good)
        {
            good.push(hash);
        }

        for (const auto& [id, c] : s.chosen)
        {
            chosen.set(id, Json().set("fleet", c.fleet).set("since", base::Time::toIso(c.since)));
        }

        for (const auto& [id, at] : s.asked)
        {
            asked.set(id, base::Time::toIso(at));
        }

        if (s.checked.since)
        {
            o->set("checked", Json()
                                  .set("trust", s.checked.trust)
                                  .set("since", base::Time::toIso(*s.checked.since))
                                  .set("good", std::move(good)));
        }

        if (!s.chosen.empty())
        {
            o->set("chosen", std::move(chosen));
        }

        if (!s.asked.empty())
        {
            o->set("asked", std::move(asked));
        }

        if (!s.assigned.empty())
        {
            o->set("assigned", *Json::parse(s.assigned));
        }
    }

    // What was accepted has to be right: starting empty would let an old catalogue or a withdrawn grant back in. The rest can be found out again.
    static bool read(const Json& o, State* s)
    {
        if (o.contains("catalogues") && !s->catalogues.restore(o["catalogues"].dump()))
        {
            return false;
        }

        if (o.contains("grants") && !s->grants.restore(o["grants"].dump()))
        {
            return false;
        }

        for (const auto& [id, c] : o["chosen"].object())
        {
            const auto since = base::Time::parseIso(c["since"].asString());

            if (!Grant::validId(id) || !since)
            {
                return false;
            }

            s->chosen[id] = { c["fleet"].asBool(false), *since };
        }

        for (const auto& [id, at] : o["asked"].object())
        {
            if (const auto t = base::Time::parseIso(at.asString()); t && Grant::validId(id))
            {
                s->asked[id] = *t;
            }
        }

        s->assigned = AssignedRecord::parse(o["assigned"].dump()).dump();
        s->checked.since = base::Time::parseIso(o["checked"]["since"].asString());
        s->checked.trust = o["checked"]["trust"].integer().value_or(-1);

        for (const Json& hash : o["checked"]["good"].array())
        {
            s->checked.good.insert(hash.asString());
        }

        return true;
    }
};

// Only to look at: what is damaged is left out.
class SelfServiceReader
{
public:
    static void write(const State& s, Json* o)
    {
        if (s.advice.at)
        {
            o->set("advice", Json().set("at", base::Time::toIso(*s.advice.at)).set("items", s.advice.what.toJson()));
        }

        Json all = Json::Array{};

        for (const State::Help& h : s.help)
        {
            all.push(Json()
                         .set("id", h.id)
                         .set("at", base::Time::toIso(h.at))
                         .set("subject", h.subject)
                         .set("state", h.state));
        }

        if (!s.help.empty())
        {
            o->set("help", std::move(all));
        }
    }

    static void read(const Json& o, State* s)
    {
        const auto advised = base::Time::parseIso(o["advice"]["at"].asString());
        if (const auto items = FleetAdvice::read(o["advice"]["items"]); items && advised)
        {
            s->advice = { *items, advised };
        }

        for (const Json& h : o["help"].array())
        {
            const auto at = base::Time::parseIso(h["at"].asString());
            const std::string state = h["state"].asString();
            const bool good = at && HelpRequest::validId(h["id"].asString()) &&
                              !HelpRequest::subjectText(h["subject"].asString()).empty() &&
                              (state.empty() || HelpState::stateOf(state));
            if (good && s->help.size() < State::kMaxHelp)
            {
                s->help.push_back({ h["id"].asString(), *at, h["subject"].asString(), state });
            }
        }
    }
};

} // namespace

std::string Attempt::name(Result r)
{
    const auto it = std::find_if(std::begin(kResults), std::end(kResults),
                                 [r](const auto& e)
                                 {
                                     return e.first == r;
                                 });
    return std::string(it->second);
}

std::optional<Attempt::Result> Attempt::fromName(std::string_view name)
{
    const auto it = std::find_if(std::begin(kResults), std::end(kResults),
                                 [name](const auto& e)
                                 {
                                     return e.second == name;
                                 });
    return it == std::end(kResults) ? std::nullopt : std::optional<Result>(it->first);
}

void State::report(std::string record)
{
    unsent.push_back(std::move(record));

    if (unsent.size() > kMaxUnsent)
    {
        unsent.erase(unsent.begin());
    }
}

void State::ended(const std::string& product, const Attempt& attempt)
{
    history.push_back({ product, attempt });

    if (history.size() > kMaxHistory)
    {
        history.erase(history.begin());
    }
}

std::string State::toJson() const
{
    Json list = Json::Object{};

    for (const auto& [name, p] : products)
    {
        list.set(name, ProductReader::write(p));
    }

    Json o;
    o.set("format", 1).set("products", std::move(list));
    Json gone = Json::Object{};

    for (const auto& [name, v] : had)
    {
        gone.set(name, v.toString());
    }

    if (!had.empty())
    {
        o.set("had", std::move(gone));
    }

    Json past = Json::Array{};

    for (const Past& h : history)
    {
        past.push(ProductReader::write(h.attempt).set("product", h.product));
    }

    if (!history.empty())
    {
        o.set("history", std::move(past));
    }

    if (paused)
    {
        o.set("paused", true);
    }

    if (!machine.empty())
    {
        o.set("machine", machine);
    }

    if (!trust.empty())
    {
        o.set("trust", Json::parse(trust).value_or(Json()));
    }

    if (const std::string p = policies.toJson(); !p.empty())
    {
        o.set("policies", *Json::parse(p));
    }

    SoftwareReader::write(*this, &o);

    if (!member.machine.empty())
    {
        o.set("member", MemberReader::write(member));
    }

    if (!settings.empty())
    {
        o.set("settings", settings);
    }

    if (!kept.empty())
    {
        o.set("kept", kept);
    }

    if (!system.empty())
    {
        o.set("system", system);
    }

    if (!commands.last.empty() || !commands.used.empty() || !commands.usedByTwo.empty())
    {
        o.set("commands", CommandsReader::write(commands));
    }

    if (!tasks.empty())
    {
        o.set("tasks", tasks);
    }

    SelfServiceReader::write(*this, &o);

    if (!messages.empty())
    {
        o.set("messages", MessagesReader::write(messages));
    }

    Json waiting = Json::Array{};

    for (const std::string& r : unsent)
    {
        waiting.push(r);
    }

    if (!unsent.empty())
    {
        o.set("unsent", std::move(waiting));
    }

    if (toldAt)
    {
        o.set("told", Json().set("what", told).set("at", base::Time::toIso(*toldAt)));
    }

    return o.dump(2) + "\n";
}

std::optional<State> State::fromJson(std::string_view json, std::string* error)
{
    const auto fail = [error](const std::string& m)
    {
        *error = m;
        return std::nullopt;
    };

    std::string why;
    const auto doc = json.size() > kMaxBytes ? std::nullopt : Json::parse(json, &why);

    if (!doc || !doc->isObject())
    {
        return fail("not valid JSON " + why);
    }

    if ((*doc)["format"].integer() != 1)
    {
        return fail("written by another version");
    }

    if (!(*doc)["products"].isObject())
    {
        return fail("products are missing");
    }

    State s;

    if (doc->contains("policies") && !s.policies.restore((*doc)["policies"].dump()))
    {
        return fail("the policy record is damaged");
    }

    for (const auto& [name, value] : (*doc)["products"].object())
    {
        const auto p = ProductReader::read(value);

        if (!p)
        {
            return fail("the record of " + name + " is damaged");
        }

        s.products[name] = *p;
    }

    for (const auto& [name, value] : (*doc)["had"].object())
    {
        const auto v = Version::parse(value.asString());

        if (!v)
        {
            return fail("the record of what was removed is damaged");
        }

        s.had.emplace(name, *v);
    }

    if (!SoftwareReader::read(*doc, &s))
    {
        return fail("the record of the catalogue is damaged");
    }

    if (doc->contains("trust"))
    {
        s.trust = (*doc)["trust"].dump(); // Trust checks it, signature and all
    }

    if (!(*doc)["paused"].isNull() && !(*doc)["paused"].isBool())
    {
        return fail("the record of the pause is damaged");
    }

    s.paused = (*doc)["paused"].asBool(false);
    s.machine = (*doc)["machine"].asString();

    if (s.machine.size() > 64)
    {
        return fail("the machine ID is too long");
    }

    s.member = MemberReader::read((*doc)["member"]);
    s.settings = (*doc)["settings"].asString();
    s.kept = (*doc)["kept"].asString();
    s.system = (*doc)["system"].asString();

    if (doc->contains("commands"))
    {
        const auto c = CommandsReader::read((*doc)["commands"]);

        if (!c)
        {
            return fail("the record of commands is damaged");
        }

        s.commands = *c;
    }

    s.tasks = (*doc)["tasks"].asString();
    s.messages = MessagesReader::read((*doc)["messages"]);
    SelfServiceReader::read(*doc, &s);

    for (const Json& r : (*doc)["unsent"].array())
    {
        if (s.unsent.size() < kMaxUnsent && r.isString())
        {
            s.unsent.push_back(r.asString());
        }
    }

    s.toldAt = base::Time::parseIso((*doc)["told"]["at"].asString());

    if (s.toldAt)
    {
        s.told = (*doc)["told"]["what"].asString();
    }

    for (const Json& h : (*doc)["history"].array())
    { // only to look at: a damaged line is left out
        const auto a = ProductReader::attempt(h);
        if (a && h["product"].isString() && s.history.size() < kMaxHistory)
        {
            s.history.push_back({ h["product"].asString(), *a });
        }
    }

    return s;
}

StateFile::StateFile(Host& host, std::string folder)
    : m_host(host),
      m_folder(std::move(folder))
{}

std::string StateFile::path(std::string_view name) const
{
    return m_host.paths().join(m_folder, name);
}

// state.new is only read when the machine stopped between the two renames, so state.jsn is gone: it was complete by then.
std::optional<State> StateFile::load(std::string* why) const
{
    bool any = false;
    std::string damage;

    for (const char* name : { "state.jsn", "state.new", "state.bak" })
    {
        if (!Files::exists(m_host, path(name)))
        {
            continue;
        }

        any = true;
        std::string error;

        const auto bytes = Files::read(m_host, path(name), State::kMaxBytes, &error);
        if (auto s = bytes ? State::fromJson(*bytes, &error) : std::nullopt)
        {
            return s;
        }

        damage = path(name) + ": " + error;
    }

    if (!any)
    {
        return State{};
    }

    *why = "The record of earlier updates is damaged (" + damage + ")";
    return std::nullopt;
}

bool StateFile::save(const State& state, std::string* why) const
{
    const std::string current = path("state.jsn"), next = path("state.new"), backup = path("state.bak");
    const std::string json = state.toJson();

    if (!State::fromJson(json, why))
    {
        return false; // what could not be read again never replaces what can
    }

    m_host.remove(next); // one from before may be open to others

    if (!Files::writePrivate(m_host, next, json, why))
    {
        return false;
    }

    if (Files::exists(m_host, current))
    {
        m_host.remove(backup);

        if (!m_host.rename(current, backup))
        {
            *why = "cannot write " + backup;
            return false;
        }
    }

    if (!m_host.rename(next, current))
    {
        *why = "cannot write " + current;
        return false;
    }

    return true;
}

} // namespace updraft::legacy
