#include "AuditLog.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Approver.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/Rights.h"
#include "updraft/model/KeyFingerprint.h"

#include <algorithm>
#include <iostream>
#include <utility>

using updraft::base::Crypto;
using updraft::base::Json;
using updraft::base::Time;
using updraft::base::TimePoint;
using updraft::fleet::AuditEntry;
using updraft::fleet::AuditPage;
using updraft::fleet::AuditQuery;
using updraft::fleet::CommandCodec;

bool AuditLog::createTables(std::string* err) const
{
    const bool ok = m_db.execute(R"(CREATE TABLE IF NOT EXISTS server_audit (
            id $ID, ts TEXT NOT NULL, event TEXT NOT NULL, outcome TEXT NOT NULL, subject TEXT NOT NULL, detail TEXT NOT NULL))");

    if (!ok && err)
    {
        *err = m_db.lastError();
    }

    return ok;
}

void AuditLog::add(const std::string& event, const std::string& outcome, const std::string& subject, Json detail,
                   TimePoint now)
{
    AuditEntry entry;
    entry.ts = Time::toIso(now);
    entry.event = event;
    entry.outcome = outcome;
    entry.subject = AuditEntry::clean(subject, 64);
    entry.detail = std::move(detail);
    const auto id = m_db.insert("INSERT INTO server_audit(ts, event, outcome, subject, detail) VALUES (?,?,?,?,?)",
                                { entry.ts, entry.event, entry.outcome, entry.subject, entry.detail.dump() });

    if (!id)
    {
        std::cerr << "error: could not write the server's record (" << event << "): " << m_db.lastError() << "\n";
        return;
    }

    entry.id = *id;

    if (m_sink && event != "export-failed")
    {
        m_sink(entry); // exporting a failed export would only fail again
    }
}

Json AuditLog::byWhom(Json detail) const
{
    if (!m_actor.empty())
    {
        detail.set("by", AuditEntry::clean(m_actor, 128));
    }

    return detail;
}

void AuditLog::account(const updraft::accounts::AccountEvent& e)
{
    if (e.kind == "session-renewed")
    {
        return; // every few minutes, by the console itself
    }

    Json detail
    {
        Json::Object{}
    };

    if (!e.subject.empty())
    {
        detail.set("account", AuditEntry::clean(e.subject, 64));
    }

    if (!e.actor.empty())
    {
        detail.set("by", AuditEntry::clean(e.actor, 128));
    }

    if (!e.detail.empty())
    {
        detail.set("note", AuditEntry::clean(e.detail, 200));
    }

    // anyone can fail to sign in: only the first few of a minute are listed
    if (e.kind == "sign-in-failed")
    {
        refused(Refusal::SignIn, e.kind, std::move(detail), e.when);
    }
    else
    {
        add(e.kind, "ok", {}, std::move(detail), e.when);
    }
}

Json AuditLog::shortList(const std::vector<std::string>& names)
{
    Json out = Json::Array{};

    for (std::size_t i = 0; i < std::min(names.size(), kMaxNames); ++i)
    {
        out.push(AuditEntry::clean(names[i], 64));
    }

    return out;
}

void AuditLog::command(const std::string& event, std::string_view envelope, const std::string& secondKey, TimePoint now)
{
    const auto env = updraft::fleet::CommandEnvelope::parse(envelope);
    const auto decoded = env ? CommandCodec::decode(env->payload) : std::nullopt;

    if (!decoded)
    {
        return; // the queue took it, so it decodes
    }

    Json targets;
    Json detail;

    targets.set("all", decoded->allMachines)
        .set("host_groups", shortList(decoded->hostGroups))
        .set("machines", shortList(decoded->machines))
        .set("machine_count", std::int64_t(decoded->machines.size()))
        .set("group_count", std::int64_t(decoded->hostGroups.size()));
    detail.set("action", CommandCodec::actionName(decoded->action))
        .set("serial", decoded->serial)
        .set("expires", Time::toIso(decoded->expires))
        .set("targets", std::move(targets));

    Json keys = Json::Array{};

    for (const updraft::Signature& one : env->signatures)
    {
        keys.push(one.key);
    }

    if (updraft::KeyFingerprint::valid(secondKey))
    {
        keys.push(secondKey); // PendingCommands checked it
    }

    detail.set("account", decoded->account)
        .set("keys", std::move(keys))
        .set("verified", m_trust.approversOf(*env, now).ok());

    if (!decoded->product.empty())
    {
        detail.set("product", AuditEntry::clean(decoded->product, 100));
    }

    if (!decoded->version.empty())
    {
        detail.set("version", AuditEntry::clean(decoded->version, 64));
    }

    add(event, "ok", decoded->id, byWhom(std::move(detail)), now);
}

void AuditLog::rulesChanged(const Json& before, const Json& after, TimePoint now)
{
    std::map<std::string, std::string> was;
    std::map<std::string, std::string> is;

    for (const Json& r : before["rules"].array())
    {
        was[r["id"].asString()] = r.dump();
    }

    for (const Json& r : after["rules"].array())
    {
        is[r["id"].asString()] = r.dump();
    }

    std::vector<std::string> added;
    std::vector<std::string> changed;
    std::vector<std::string> removed;

    for (const auto& [id, text] : is)
    {
        const auto old = was.find(id);
        if (old == was.end())
        {
            added.push_back(id);
        }
        else if (old->second != text)
        {
            changed.push_back(id);
        }
    }

    for (const auto& [id, text] : was)
    {
        if (!is.contains(id))
        {
            removed.push_back(id);
        }
    }

    Json detail;

    detail.set("rules", std::int64_t(is.size()));

    const std::pair<const char*, const std::vector<std::string>*> lists[] =
    {
        {
            "added",
            &added
        },
        {
            "changed",
            &changed
        },
        {
            "removed",
            &removed
        }
    };

    for (const auto& [name, ids] : lists)
    {
        detail.set(name, Json().set("count", std::int64_t(ids->size())).set("ids", shortList(*ids)));
    }

    add("rules-changed", "ok", {}, byWhom(std::move(detail)), now);
}

// One entry per thing read and window: the console asks for the same output every few seconds while it is open.
void AuditLog::read(const std::string& event, const std::string& subject, const std::string& machine, TimePoint now)
{
    const std::string key = event + '\n' + subject + '\n' + machine + '\n' + m_actor;

    const auto last = m_reads.find(key);
    if (last != m_reads.end() && now >= last->second && now - last->second < kReadWindow)
    {
        return;
    }

    const auto matches = [&](const auto& r)
    {
        return now < r.second || now - r.second >= kReadWindow;
    };

    std::erase_if(m_reads, matches);

    if (m_reads.size() >= kMaxReadsRemembered) // forgetting one early only means it may be listed again
    {
        const auto isBefore = [](const auto& a, const auto& b)
        {
            return a.second < b.second;
        };

        m_reads.erase(std::ranges::min_element(m_reads, isBefore));
    }

    m_reads[key] = now;

    Json detail
    {
        Json::Object{}
    };

    if (!machine.empty())
    {
        detail.set("machine", AuditEntry::clean(machine, 64));
    }

    add(event, "ok", subject, byWhom(std::move(detail)), now);
}

Json AuditLog::reasonOf(const std::string& reason)
{
    return Json().set("reason", AuditEntry::clean(reason, 200));
}

void AuditLog::commandRefused(const std::string& reason, TimePoint now)
{
    refused(Refusal::Admin, "command-refused", byWhom(reasonOf(reason)), now);
}

void AuditLog::approvalRefused(const std::string& reason, TimePoint now)
{
    refused(Refusal::Admin, "signing-refused", byWhom(reasonOf(reason)), now);
}

void AuditLog::rulesRefused(const std::string& reason, TimePoint now)
{
    refused(Refusal::Admin, "rules-refused", byWhom(reasonOf(reason)), now);
}

void AuditLog::requestRefused(Refusal group, const std::string& path, const std::string& reason, TimePoint now)
{
    refused(group, "request-refused", byWhom(reasonOf(reason).set("route", routeOf(path))), now);
}

std::string AuditLog::routeOf(const std::string& path)
{
    static const std::vector<std::string> routes =
    {
        "/v1/report", "/metrics", "/admin/fleet", "/admin/machines", "/admin/rules", "/admin/compliance", "/admin/jobs",
        "/admin/schedules", "/admin/commands", "/admin/audit", "/admin/rollout", "/admin/pending", "/admin/drafts",
        "/admin/automation", "/admin/trust", "/admin/enrolment", "/admin/machine-settings", "/admin/policy",
        "/admin/catalog", "/admin/releases", "/admin/uploads", "/admin/icons", "/admin/requests", "/admin/signer",
        "/admin/desk", "/oauth", "/admin/session", "/admin/access-keys", "/mcp", "/admin/accounts", "/admin/settings",
        "/admin/sign-in", "/admin/tags", "/admin/wake", "/admin/software-requests", "/admin/assignments",
        "/admin/machine-categories", "/admin/smart-groups", "/admin/exceptions", "/admin/alerts", "/admin/changes"
    };

    for (const std::string& r : routes)
    {
        if (path == r || path.rfind(r + "/", 0) == 0)
        {
            return r;
        }
    }

    return path.rfind("/admin/", 0) == 0 ? "/admin/..." : "other";
}

// Anyone who can reach the server can cause these, so only the first few of a window are listed; the rest are counted.
void AuditLog::refused(Refusal group, const std::string& event, Json detail, TimePoint now)
{
    flush(now);

    Window& window = m_windows[group];

    if (window.listed == 0)
    {
        window.start = now;
    }

    if (window.listed >= kRefusalsPerWindow)
    {
        ++window.unlisted;
        return;
    }

    ++window.listed;
    add(event, "refused", {}, std::move(detail), now);
}

void AuditLog::flush(TimePoint now, bool closing)
{
    for (const Refusal group : { Refusal::Machine, Refusal::AdminToken, Refusal::Admin, Refusal::SignIn })
    {
        const Window& window = m_windows[group];
        if (closing || now < window.start || now - window.start >= kRefusalWindow)
        {
            close(group, now);
        }
    }
}

void AuditLog::close(Refusal group, TimePoint now)
{
    static const std::map<Refusal, const char*> names =
    {
        {
            Refusal::Machine,
            "machine"
        },
        {
            Refusal::AdminToken,
            "admin token"
        },
        {
            Refusal::Admin,
            "admin"
        },
        {
            Refusal::SignIn,
            "sign-in"
        }
    };

    const std::int64_t unlisted = std::exchange(m_windows[group], Window{}).unlisted;
    if (unlisted > 0)
    {
        add("requests-refused", "refused", {}, Json().set("count", unlisted).set("group", names.at(group)), now);
    }
}

void AuditLog::swept(const Json& counts, const std::string& error, TimePoint now)
{
    Json detail = counts;

    if (!error.empty())
    {
        detail.set("reason", AuditEntry::clean(error, 200));
    }

    add("sweep", error.empty() ? "ok" : "failed", {}, std::move(detail), now);
}

void AuditLog::exportFailed(std::int64_t dropped, const std::string& reason, TimePoint now)
{
    add("export-failed", "failed", {}, reasonOf(reason).set("dropped", dropped), now);
}

std::optional<AuditPage> AuditLog::page(const AuditQuery& q) const
{
    const std::string columns = "SELECT id, ts, event, outcome, subject, detail FROM server_audit ";
    auto rows = q.after ? m_db.query(columns + "WHERE id > ? ORDER BY id LIMIT ?", { *q.after, q.limit + 1 })
                        : m_db.query(columns + "ORDER BY id DESC LIMIT ?", { q.limit });
    const auto first = m_db.queryRow("SELECT COALESCE(MIN(id), 0) FROM server_audit");

    if (!rows || !first)
    {
        return std::nullopt;
    }

    if (!q.after)
    {
        std::ranges::reverse(*rows);
    }

    AuditPage page;
    page.more = std::int64_t(rows->size()) > q.limit;

    if (page.more)
    {
        rows->pop_back();
    }

    for (const updraft::db::Row& r : *rows)
    {
        AuditEntry entry;
        entry.id = r.integer(0);
        entry.ts = r.text(1);
        entry.event = r.text(2);
        entry.outcome = r.text(3);
        entry.subject = r.text(4);
        entry.detail = Json::parse(r.text(5)).value_or(Json(Json::Object{}));

        page.entries.push_back(std::move(entry));
    }

    page.first = first->integer(0);
    page.next = page.entries.empty() ? q.after.value_or(0) : page.entries.back().id;
    return page;
}
