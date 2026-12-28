#include "Reader.h"

#include "updraft/base/Json.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/rollout/ApprovedRing.h"
#include "updraft/rollout/CommandChange.h"
#include "updraft/rollout/Event.h"
#include "updraft/rollout/Halt.h"
#include "updraft/rollout/Override.h"
#include "updraft/rollout/Plan.h"
#include "updraft/rollout/PlanCodec.h"
#include "updraft/rollout/Ring.h"
#include "updraft/rollout/Send.h"
#include "updraft/rollout/VersionChange.h"

#include <cctype>
#include <initializer_list>
#include <set>

namespace updraft::rollout
{

bool Reader::plan(const base::Json& o, Plan* p)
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

bool Reader::keys(const base::Json& o, const std::string& what, std::initializer_list<std::string_view> known)
{
    if (!o.isObject())
    {
        return fail(what + ": expected an object");
    }

    for (const auto& [k, v] : o.object())
    {
        if (std::ranges::find(known, k) == known.end())
        {
            return fail(what + ": unknown key '" + k + "'");
        }
    }

    return true;
}

bool Reader::text(const base::Json& o, const char* key, std::size_t max, std::string* out)
{
    if (!o[key].isString() || o[key].asString().empty() || o[key].asString().size() > max)
    {
        return fail(std::string(key) + ": expected text of 1 to " + std::to_string(max) + " bytes");
    }

    *out = o[key].asString();

    return true;
}

bool Reader::time(const base::Json& o, const char* key, base::TimePoint* out)
{
    const auto iso = base::Time::parseIso(o[key].asString());

    if (!iso)
    {
        return fail(std::string(key) + ": expected a time like 2026-12-20T10:00:00Z");
    }

    *out = *iso;

    return true;
}

bool Reader::names(const base::Json& v, const std::string& what, std::size_t max, std::vector<std::string>* out)
{
    if (!v.isArray() || v.size() == 0 || v.size() > max)
    {
        return fail(what + ": expected a list of 1 to " + std::to_string(max));
    }

    for (const base::Json& e : v.array())
    {
        if (!e.isString() || e.asString().empty())
        {
            return fail(what + ": expected text");
        }

        out->push_back(e.asString());
    }

    return true;
}

bool Reader::change(const base::Json& o, Plan* p)
{
    const std::string& type = o["type"].asString();

    if (type == "version")
    {
        VersionChange change;

        if (!keys(o, "change", { "type", "product", "version", "channel", "policy_file" }))
        {
            return false;
        }

        if (!text(o, "product", 100, &change.product) || !text(o, "version", 100, &change.version) ||
            !text(o, "channel", 40, &change.channel))
        {
            return false;
        }

        if (!text(o, "policy_file", 4096, &change.policyFile))
        {
            return false;
        }

        p->version = std::move(change);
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

    CommandChange change;

    if (!whole(o, "valid_for_minutes", 1, 30 * 24 * 60, &change.validForMinutes) || !command(o, &change.command))
    {
        return false;
    }

    p->command = std::move(change);
    return true;
}

bool Reader::command(const base::Json& o, fleet::Command* out)
{
    const auto action = fleet::CommandCodec::actionFromName(o["action"].asString());
    if (!action || !CommandChange::allowed(*action))
    {
        return fail("change: a staged command must be run-script or packages");
    }

    base::Json wire;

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
    const auto decoded = fleet::CommandCodec::decode(wire.dump(), &bad);

    if (!decoded)
    {
        return fail("change: " + bad);
    }

    out->action = decoded->action;
    out->script = decoded->script;
    out->packages = decoded->packages;
    return true;
}

bool Reader::rings(const base::Json& v, Plan* p)
{
    if (!v.isArray() || v.size() == 0 || v.size() > std::size_t(Plan::kMaxRings))
    {
        return fail("rings: expected a list of 1 to 10");
    }

    for (const base::Json& o : v.array())
    {
        Ring ring;

        if (!keys(o, "ring", { "percent", "host_groups", "soak_minutes", "max_failure_percent", "min_results" }))
        {
            return false;
        }

        if (o.contains("percent") && !whole(o, "percent", 1, 100, &ring.target.percent))
        {
            return false;
        }

        if (o.contains("host_groups") && !names(o["host_groups"], "host_groups", 20, &ring.target.groups))
        {
            return false;
        }

        if (!whole(o, "soak_minutes", 0, Plan::kMaxSoakMinutes, &ring.soakMinutes) ||
            !whole(o, "max_failure_percent", 0, 99, &ring.guard.maxFailurePercent) ||
            !whole(o, "min_results", 1, 100000, &ring.guard.minResults))
        {
            return false;
        }

        p->rings.push_back(std::move(ring));
    }

    return true;
}

bool Reader::approvedRings(const base::Json& v, Plan* p)
{
    if (!v.isArray() || v.size() > p->rings.size())
    {
        return fail("signed: expected a list no longer than the rings");
    }

    std::set<std::string> machines;
    std::set<std::string> commands;

    for (std::size_t i = 0; i < v.size(); ++i)
    {
        ApprovedRing ring;
        const base::Json& one = v[i];

        if (!keys(one, "signed", { "at", "mark", "policy_serial", "sends", "override" }) || !time(one, "at", &ring.at))
        {
            return false;
        }

        if (p->version ? !versionRecord(one, *p, &ring) : !commandRecord(one, &ring, &machines, &commands))
        {
            return false;
        }

        if (one.contains("override") && !overrideRecord(one["override"], i, &ring))
        {
            return false;
        }

        p->approvedRings.push_back(std::move(ring));
    }

    return commands.size() <= std::size_t(Plan::kMaxSends) || fail("signed: too many commands");
}

bool Reader::versionRecord(const base::Json& o, const Plan& p, ApprovedRing* r)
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

bool Reader::commandRecord(const base::Json& record, ApprovedRing* ring, std::set<std::string>* machines,
                           std::set<std::string>* commands)
{
    if (record.contains("mark") || record.contains("policy_serial"))
    {
        return fail("signed: a command rollout edits no policy");
    }

    if (!record["sends"].isArray())
    {
        return fail("sends: expected a list");
    }

    for (const base::Json& one : record["sends"].array())
    {
        Send send;

        if (!sendRecord(one, &send, machines, commands))
        {
            return false;
        }

        ring->sends.push_back(std::move(send));
    }

    return true;
}

bool Reader::sendRecord(const base::Json& record, Send* send, std::set<std::string>* machines,
                        std::set<std::string>* commands)
{
    if (!keys(record, "sends", { "command", "machines", "confirmed" }) || !text(record, "command", 64, &send->command))
    {
        return false;
    }

    if (!names(record["machines"], "machines", 1000, &send->machines) || !record["confirmed"].isBool())
    {
        return fail("sends: confirmed must be true or false");
    }

    send->confirmed = record["confirmed"].asBool();

    if (!plain(send->command) || !commands->insert(send->command).second)
    {
        return fail("sends: invalid or repeated command id");
    }

    for (const std::string& machine : send->machines)
    {
        if (!plain(machine) || !machines->insert(machine).second)
        {
            return fail("sends: invalid machine id, or a machine named twice");
        }
    }

    return true;
}

bool Reader::overrideRecord(const base::Json& o, std::size_t ring, ApprovedRing* r)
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

    const base::Json& acceptedFailures = o["accepted_failures"];

    if (!acceptedFailures.isArray() || acceptedFailures.size() != ring)
    {
        return fail("override: accepted_failures needs one number per earlier ring");
    }

    for (const base::Json& n : acceptedFailures.array())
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

bool Reader::halt(const base::Json& o, Plan* p)
{
    if (o.isNull())
    {
        return true;
    }

    Halt halt;

    if (!keys(o, "halt", { "at", "ring", "reason" }) || !time(o, "at", &halt.at) ||
        !text(o, "reason", 2000, &halt.reason))
    {
        return false;
    }

    if (!whole(o, "ring", 1, Plan::kMaxRings, &halt.ring) || halt.ring > int(p->approvedRings.size()))
    {
        return fail("halt: that ring was never approved");
    }

    --halt.ring; // counted from 1 in the file, as people do
    p->halt = std::move(halt);
    return true;
}

bool Reader::finished(const base::Json& o, Plan* p)
{
    if (!o.contains("finished"))
    {
        return true;
    }

    base::TimePoint timePoint;

    if (!time(o, "finished", &timePoint))
    {
        return false;
    }

    if (p->approvedRings.size() != p->rings.size() || p->halt)
    {
        return fail("finished: rings are still open");
    }

    p->finished = timePoint;
    return true;
}

bool Reader::events(const base::Json& v, Plan* p)
{
    if (!v.isArray() || v.size() > std::size_t(Plan::kMaxEvents))
    {
        return fail("events: expected a list of at most 200");
    }

    for (const base::Json& o : v.array())
    {
        Event event;

        if (!keys(o, "events", { "at", "text" }) || !time(o, "at", &event.at) || !text(o, "text", 4000, &event.text))
        {
            return false;
        }

        p->events.push_back(std::move(event));
    }

    return true;
}

} // namespace updraft::rollout
