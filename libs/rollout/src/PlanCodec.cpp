#include "updraft/rollout/Plan.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <set>

namespace updraft::rollout
{

using base::Json;
using base::Text;
using base::Time;

namespace
{

// Reads one plan document. The first thing that is wrong ends it, with its place in the reason.
class Reader
{
public:
    std::string why;

    bool plan(const Json& o, Plan* p)
    {
        if (!keys(o, "plan",
                  {
                      "format", "id", "name", "server", "revision", "created", "change", "rings", "signed", "halt",
                      "finished", "events"
                  }))
        {
            return false;
        }

        if (o["format"].integer() != PlanCodec::kFormat)
        {
            return fail("format: this version reads format 1 only");
        }

        if (!text(o, "id", 64, &p->id) || !validId(p->id))
        {
            return fail("id: expected rollout- and 16 hexadecimal digits");
        }

        if (!text(o, "name", 400, &p->name) || !text(o, "server", 500, &p->server))
        {
            return false;
        }

        if (!whole(o, "revision", 0, kMaxInt, &p->revision) || !time(o, "created", &p->created))
        {
            return false;
        }

        if (!change(o["change"], p) || !rings(o["rings"], p))
        {
            return false;
        }

        if (const std::string bad = p->problem(); !bad.empty())
        {
            return fail(bad);
        }

        return approvedRings(o["signed"], p) && halt(o["halt"], p) && finished(o, p) && events(o["events"], p);
    }

private:
    static constexpr std::int64_t kMaxInt = std::int64_t(1) << 53;

    bool fail(std::string reason)
    {
        if (why.empty())
        {
            why = std::move(reason);
        }

        return false;
    }

    bool keys(const Json& o, const std::string& what, std::initializer_list<std::string_view> known)
    {
        if (!o.isObject())
        {
            return fail(what + ": expected an object");
        }

        for (const auto& [k, v] : o.object())
        {
            if (std::find(known.begin(), known.end(), k) == known.end())
            {
                return fail(what + ": unknown key '" + k + "'");
            }
        }

        return true;
    }

    bool text(const Json& o, const char* key, std::size_t max, std::string* out)
    {
        if (!o[key].isString() || o[key].asString().empty() || o[key].asString().size() > max)
        {
            return fail(std::string(key) + ": expected text of 1 to " + std::to_string(max) + " bytes");
        }

        *out = o[key].asString();
        return true;
    }

    template <typename Int>
    bool whole(const Json& o, const char* key, std::int64_t min, std::int64_t max, Int* out)
    {
        const auto n = o[key].integer();

        if (!n || *n < min || *n > max)
        {
            return fail(std::string(key) + ": expected a whole number from " + std::to_string(min) + " to " +
                        std::to_string(max));
        }

        *out = Int(*n);
        return true;
    }

    bool time(const Json& o, const char* key, base::TimePoint* out)
    {
        const auto t = Time::parseIso(o[key].asString());

        if (!t)
        {
            return fail(std::string(key) + ": expected a time like 2026-12-20T10:00:00Z");
        }

        *out = *t;
        return true;
    }

    bool names(const Json& v, const std::string& what, std::size_t max, std::vector<std::string>* out)
    {
        if (!v.isArray() || v.size() == 0 || v.size() > max)
        {
            return fail(what + ": expected a list of 1 to " + std::to_string(max));
        }

        for (const Json& e : v.array())
        {
            if (!e.isString() || e.asString().empty())
            {
                return fail(what + ": expected text");
            }

            out->push_back(e.asString());
        }

        return true;
    }

    static bool validId(const std::string& id)
    {
        const auto hex = [](char c)
        {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        };

        return id.size() == 24 && id.rfind("rollout-", 0) == 0 && std::all_of(id.begin() + 8, id.end(), hex);
    }

    bool change(const Json& o, Plan* p)
    {
        const std::string& type = o["type"].asString();

        if (type == "version")
        {
            VersionChange v;

            if (!keys(o, "change", { "type", "product", "version", "channel", "policy_file" }))
            {
                return false;
            }

            if (!text(o, "product", 100, &v.product) || !text(o, "version", 100, &v.version) ||
                !text(o, "channel", 40, &v.channel))
            {
                return false;
            }

            if (!text(o, "policy_file", 4096, &v.policyFile))
            {
                return false;
            }

            p->version = std::move(v);
            return true;
        }

        if (type != "command")
        {
            return fail("change: type must be version or command");
        }

        if (!keys(o, "change", { "type", "action", "script", "packages", "valid_for_minutes" }))
        {
            return false;
        }

        CommandChange c;

        if (!whole(o, "valid_for_minutes", 1, 30 * 24 * 60, &c.validForMinutes) || !command(o, &c.command))
        {
            return false;
        }

        p->command = std::move(c);
        return true;
    }

    // The command's own codec checks the script or packages: the same rules the agents apply.
    bool command(const Json& o, fleet::Command* out)
    {
        const auto action = fleet::CommandCodec::actionFromName(o["action"].asString());
        if (!action || !CommandChange::allowed(*action))
        {
            return fail("change: a staged command must be run-script or packages");
        }

        Json wire;
        wire.set("v", 1)
            .set("id", "plan")
            .set("account", "plan")
            .set("serial", 1)
            .set("issued", "2026-01-01T00:00:00Z")
            .set("expires", "2026-01-02T00:00:00Z")
            .set("all", true)
            .set("action", o["action"]);

        for (const char* key : { "script", "packages" })
        {
            if (o.contains(key))
            {
                wire.set(key, o[key]);
            }
        }

        std::string bad;
        const auto c = fleet::CommandCodec::decode(wire.dump(), &bad);

        if (!c)
        {
            return fail("change: " + bad);
        }

        out->action = c->action;
        out->script = c->script;
        out->packages = c->packages;
        return true;
    }

    bool rings(const Json& v, Plan* p)
    {
        if (!v.isArray() || v.size() == 0 || v.size() > std::size_t(Plan::kMaxRings))
        {
            return fail("rings: expected a list of 1 to 10");
        }

        for (const Json& o : v.array())
        {
            Ring r;

            if (!keys(o, "ring", { "percent", "host_groups", "soak_minutes", "max_failure_percent", "min_results" }))
            {
                return false;
            }

            if (o.contains("percent") && !whole(o, "percent", 1, 100, &r.target.percent))
            {
                return false;
            }

            if (o.contains("host_groups") && !names(o["host_groups"], "host_groups", 20, &r.target.groups))
            {
                return false;
            }

            if (!whole(o, "soak_minutes", 0, Plan::kMaxSoakMinutes, &r.soakMinutes) ||
                !whole(o, "max_failure_percent", 0, 99, &r.guard.maxFailurePercent) ||
                !whole(o, "min_results", 1, 100000, &r.guard.minResults))
            {
                return false;
            }

            p->rings.push_back(std::move(r));
        }

        return true;
    }

    bool approvedRings(const Json& v, Plan* p)
    {
        if (!v.isArray() || v.size() > p->rings.size())
        {
            return fail("signed: expected a list no longer than the rings");
        }

        std::set<std::string> machines, commands;

        for (std::size_t i = 0; i < v.size(); ++i)
        {
            ApprovedRing r;
            const Json& o = v[i];

            if (!keys(o, "signed", { "at", "mark", "policy_serial", "sends", "override" }) || !time(o, "at", &r.at))
            {
                return false;
            }

            if (p->version ? !versionRecord(o, *p, &r) : !commandRecord(o, &r, &machines, &commands))
            {
                return false;
            }

            if (o.contains("override") && !overrideRecord(o["override"], i, &r))
            {
                return false;
            }

            p->approvedRings.push_back(std::move(r));
        }

        return commands.size() <= std::size_t(Plan::kMaxSends) || fail("signed: too many commands");
    }

    bool versionRecord(const Json& o, const Plan& p, ApprovedRing* r)
    {
        if (o.contains("sends"))
        {
            return fail("signed: a version rollout sends no commands");
        }

        if (!whole(o, "mark", 0, kMaxInt, &r->mark) || !whole(o, "policy_serial", 1, kMaxInt, &r->policySerial))
        {
            return false;
        }

        const bool ordered = p.approvedRings.empty() || p.approvedRings.back().policySerial < r->policySerial;
        return ordered || fail("signed: policy serials must rise");
    }

    // A machine is in one ring and one command only: naming it twice would run the script twice.
    bool commandRecord(const Json& o, ApprovedRing* r, std::set<std::string>* machines, std::set<std::string>* commands)
    {
        if (o.contains("mark") || o.contains("policy_serial"))
        {
            return fail("signed: a command rollout edits no policy");
        }

        if (!o["sends"].isArray())
        {
            return fail("sends: expected a list");
        }

        for (const Json& so : o["sends"].array())
        {
            Send s;

            if (!keys(so, "sends", { "command", "machines", "confirmed" }) || !text(so, "command", 64, &s.command))
            {
                return false;
            }

            if (!names(so["machines"], "machines", 1000, &s.machines) || !so["confirmed"].isBool())
            {
                return fail("sends: confirmed must be true or false");
            }

            s.confirmed = so["confirmed"].asBool();

            if (!plain(s.command) || !commands->insert(s.command).second)
            {
                return fail("sends: invalid or repeated command id");
            }

            for (const std::string& m : s.machines)
            {
                if (!plain(m) || !machines->insert(m).second)
                {
                    return fail("sends: invalid machine id, or a machine named twice");
                }
            }

            r->sends.push_back(std::move(s));
        }

        return true;
    }

    static bool plain(const std::string& s)
    {
        return s.size() <= 64 && std::all_of(s.begin(), s.end(),
                                             [](char c)
                                             {
                                                 return std::isalnum(static_cast<unsigned char>(c)) || c == '-' ||
                                                        c == '_' || c == '.';
                                             });
    }

    bool overrideRecord(const Json& o, std::size_t ring, ApprovedRing* r)
    {
        Override v;

        if (ring == 0)
        {
            return fail("override: the first ring has nothing to override");
        }

        if (!keys(o, "override", { "reason", "phase", "accepted_failures" }) || !text(o, "reason", 2000, &v.reason) ||
            !text(o, "phase", 20, &v.phase))
        {
            return false;
        }

        if (v.phase != "halted" && v.phase != "waiting" && v.phase != "soaking")
        {
            return fail("override: phase must be halted, waiting or soaking");
        }

        const Json& a = o["accepted_failures"];

        if (!a.isArray() || a.size() != ring)
        {
            return fail("override: accepted_failures needs one number per earlier ring");
        }

        for (const Json& n : a.array())
        {
            const auto count = n.integer();

            if (!count || *count < 0 || *count > 100000000)
            {
                return fail("override: accepted_failures must be whole numbers");
            }

            v.acceptedFailures.push_back(int(*count));
        }

        r->override = std::move(v);
        return true;
    }

    bool halt(const Json& o, Plan* p)
    {
        if (o.isNull())
        {
            return true;
        }

        Halt h;

        if (!keys(o, "halt", { "at", "ring", "reason" }) || !time(o, "at", &h.at) ||
            !text(o, "reason", 2000, &h.reason))
        {
            return false;
        }

        if (!whole(o, "ring", 1, Plan::kMaxRings, &h.ring) || h.ring > int(p->approvedRings.size()))
        {
            return fail("halt: that ring was never approved");
        }

        --h.ring; // counted from 1 in the file, as people do
        p->halt = std::move(h);
        return true;
    }

    bool finished(const Json& o, Plan* p)
    {
        if (!o.contains("finished"))
        {
            return true;
        }

        base::TimePoint t;

        if (!time(o, "finished", &t))
        {
            return false;
        }

        if (p->approvedRings.size() != p->rings.size() || p->halt)
        {
            return fail("finished: rings are still open");
        }

        p->finished = t;
        return true;
    }

    bool events(const Json& v, Plan* p)
    {
        if (!v.isArray() || v.size() > std::size_t(Plan::kMaxEvents))
        {
            return fail("events: expected a list of at most 200");
        }

        for (const Json& o : v.array())
        {
            Event e;

            if (!keys(o, "events", { "at", "text" }) || !time(o, "at", &e.at) || !text(o, "text", 4000, &e.text))
            {
                return false;
            }

            p->events.push_back(std::move(e));
        }

        return true;
    }
};

class Writer
{
public:
    static Json list(const std::vector<std::string>& items)
    {
        Json a = Json::Array{};

        for (const std::string& s : items)
        {
            a.push(s);
        }

        return a;
    }

    static Json change(const Plan& p)
    {
        Json o;

        if (p.version)
        {
            return o.set("type", "version")
                .set("product", p.version->product)
                .set("version", p.version->version)
                .set("channel", p.version->channel)
                .set("policy_file", p.version->policyFile);
        }

        o.set("type", "command");

        if (!p.command)
        {
            return o;
        }

        fleet::Command c = p.command->command;
        c.allMachines = true;

        const Json wire = Json::parse(fleet::CommandCodec::encode(c)).value_or(Json());
        for (const char* key : { "action", "script", "packages" })
        {
            if (wire.contains(key))
            {
                o.set(key, wire[key]);
            }
        }

        return o.set("valid_for_minutes", p.command->validForMinutes);
    }

    static Json ring(const Ring& r)
    {
        Json o;

        if (r.target.groups.empty())
        {
            o.set("percent", r.target.percent);
        }
        else
        {
            o.set("host_groups", list(r.target.groups));
        }

        return o.set("soak_minutes", r.soakMinutes)
            .set("max_failure_percent", r.guard.maxFailurePercent)
            .set("min_results", r.guard.minResults);
    }

    static Json record(const ApprovedRing& r, bool version)
    {
        Json o;
        o.set("at", Time::toIso(r.at));

        if (version)
        {
            o.set("mark", r.mark).set("policy_serial", r.policySerial);
        }
        else
        {
            o.set("sends", sends(r));
        }

        if (!r.override)
        {
            return o;
        }

        Json accepted = Json::Array{};

        for (int n : r.override->acceptedFailures)
        {
            accepted.push(n);
        }

        return o.set("override", Json()
                                     .set("reason", r.override->reason)
                                     .set("phase", r.override->phase)
                                     .set("accepted_failures", std::move(accepted)));
    }

private:
    static Json sends(const ApprovedRing& r)
    {
        Json a = Json::Array{};

        for (const Send& s : r.sends)
        {
            a.push(Json().set("command", s.command).set("machines", list(s.machines)).set("confirmed", s.confirmed));
        }

        return a;
    }
};

// "4h", "30m", "2d" or plain minutes.
std::optional<int> minutesOf(std::string s)
{
    int unit = 1;

    if (!s.empty() && !std::isdigit(static_cast<unsigned char>(s.back())))
    {
        unit = s.back() == 'm' ? 1 : s.back() == 'h' ? 60 : s.back() == 'd' ? 24 * 60 : 0;
        s.pop_back();
    }

    std::int64_t n = 0;

    const bool digits = !s.empty() && std::all_of(s.begin(), s.end(),
                                                  [](char c)
                                                  {
                                                      return std::isdigit(static_cast<unsigned char>(c));
                                                  });
    if (!unit || !digits || !Text::toInt64(s, &n) || n > Plan::kMaxSoakMinutes)
    {
        return std::nullopt;
    }

    return n * unit > Plan::kMaxSoakMinutes ? std::nullopt : std::optional<int>(int(n * unit));
}

std::optional<int> numberOf(std::string s, bool percent)
{
    if (percent && !s.empty() && s.back() == '%')
    {
        s.pop_back();
    }

    std::int64_t n = 0;
    const bool digits = !s.empty() && s.size() <= 6 &&
                        std::all_of(s.begin(), s.end(),
                                    [](char c)
                                    {
                                        return std::isdigit(static_cast<unsigned char>(c));
                                    });
    return digits && Text::toInt64(s, &n) ? std::optional<int>(int(n)) : std::nullopt;
}

bool ringOption(const std::string& part, Ring* r)
{
    const std::size_t eq = part.find('=');
    const std::string key = part.substr(0, eq), value = eq == std::string::npos ? std::string() : part.substr(eq + 1);
    const auto n = key == "soak" ? minutesOf(value) : numberOf(value, key == "max-failures");
    int* into = key == "soak"           ? &r->soakMinutes
                : key == "max-failures" ? &r->guard.maxFailurePercent
                : key == "min-results"  ? &r->guard.minResults
                                        : nullptr;

    if (!into || !n)
    {
        return false;
    }

    *into = *n;
    return true;
}

bool ringTarget(const std::string& s, RingTarget* t)
{
    if (s == "everyone")
    {
        t->percent = 100;
        return true;
    }

    if (s.rfind("group:", 0) == 0)
    {
        t->groups = Text::split(s.substr(6), '+');
        return std::none_of(t->groups.begin(), t->groups.end(),
                            [](const std::string& g)
                            {
                                return g.empty();
                            });
    }

    const auto n = !s.empty() && s.back() == '%' ? numberOf(s, true) : std::nullopt;
    t->percent = n.value_or(0);
    return n.has_value() && *n > 0;
}

} // namespace

std::string PlanCodec::encode(const Plan& p)
{
    Json rings = Json::Array{}, records = Json::Array{}, events = Json::Array{};

    for (const Ring& r : p.rings)
    {
        rings.push(Writer::ring(r));
    }

    for (const ApprovedRing& r : p.approvedRings)
    {
        records.push(Writer::record(r, p.version.has_value()));
    }

    for (const Event& e : p.events)
    {
        events.push(Json().set("at", Time::toIso(e.at)).set("text", e.text));
    }

    Json o;
    o.set("format", kFormat)
        .set("id", p.id)
        .set("name", p.name)
        .set("server", p.server)
        .set("revision", p.revision)
        .set("created", Time::toIso(p.created))
        .set("change", Writer::change(p))
        .set("rings", std::move(rings))
        .set("signed", std::move(records))
        .set("events", std::move(events));

    if (p.halt)
    {
        o.set("halt",
              Json().set("at", Time::toIso(p.halt->at)).set("ring", p.halt->ring + 1).set("reason", p.halt->reason));
    }

    if (p.finished)
    {
        o.set("finished", Time::toIso(*p.finished));
    }

    return o.dump(2) + "\n";
}

std::optional<Plan> PlanCodec::decode(std::string_view text, std::string* why)
{
    Reader r;
    Plan p;
    std::string bad;
    const auto doc = text.size() > kMaxBytes ? std::nullopt : Json::parse(text, &bad);

    if (!doc)
    {
        r.why = text.size() > kMaxBytes ? "the plan is too large" : "not valid JSON: " + bad;
    }

    if (doc && r.plan(*doc, &p))
    {
        return p;
    }

    if (why)
    {
        *why = r.why;
    }

    return std::nullopt;
}

std::optional<Ring> PlanCodec::ringFromText(std::string_view text, std::string* why)
{
    const std::vector<std::string> parts = Text::split(text, ',');
    Ring r;
    bool ok = ringTarget(parts.front(), &r.target);

    for (std::size_t i = 1; ok && i < parts.size(); ++i)
    {
        ok = ringOption(parts[i], &r);
    }

    if (ok)
    {
        return r;
    }

    if (why)
    {
        *why = "'" + std::string(text) +
               "' is not a ring: write 5%, everyone or group:lab+qa, then ,soak=4h ,max-failures=10% ,min-results=3";
    }

    return std::nullopt;
}

std::string PlanCodec::ringToText(const Ring& r)
{
    const std::string who = !r.target.groups.empty() ? "group:" + Text::join(r.target.groups, "+")
                            : r.target.everyone()    ? "everyone"
                                                     : r.target.text();
    const bool hours = r.soakMinutes > 0 && r.soakMinutes % 60 == 0;
    return who + ",soak=" + std::to_string(hours ? r.soakMinutes / 60 : r.soakMinutes) + (hours ? "h" : "m") +
           ",max-failures=" + std::to_string(r.guard.maxFailurePercent) +
           "%,min-results=" + std::to_string(r.guard.minResults);
}

} // namespace updraft::rollout
