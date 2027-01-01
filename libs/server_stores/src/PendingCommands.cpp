#include "PendingCommands.h"

#include "AbilityStore.h"

#include "updraft/base/Crypto.h"
#include "updraft/db/Transaction.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandEnvelope.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/Rights.h"

#include <algorithm>

using updraft::base::Crypto;
using updraft::base::Json;
using updraft::base::Time;
using updraft::base::TimePoint;
using updraft::fleet::CommandCodec;
using updraft::fleet::CommandEnvelope;
using updraft::fleet::KeyFingerprint;

bool PendingCommands::createTables(std::string* err) const
{
    const bool ok = m_db.execute(
        "CREATE TABLE IF NOT EXISTS pending_commands (id TEXT PRIMARY KEY, serial INTEGER NOT NULL, account TEXT NOT NULL, "
        "received TEXT NOT NULL, expires TEXT NOT NULL, envelope TEXT NOT NULL, UNIQUE(account, serial))");

    if (!ok && err)
    {
        *err = m_db.lastError();
    }

    return ok;
}

// Why no machine would count these signatures, "" when they are good. Everyone who signed has to be known here.
std::string PendingCommands::refusal(const CommandEnvelope& e, const updraft::fleet::Command& c, TimePoint now) const
{
    if (!m_trust.hasRoot())
    {
        return "this server can't check signatures: start it with --root and the fleet's root certificate";
    }

    const auto approvers = m_trust.approversOf(e, now);

    if (!approvers.ok())
    {
        return approvers.error;
    }

    const auto hasId = [&](const updraft::Account* a)
    {
        return a->id == c.account;
    };

    const bool own = std::ranges::any_of(approvers.approvers, hasId);
    if (!own)
    {
        return "the command names another account than the one that approved it";
    }

    for (const updraft::Account* a : approvers.approvers)
    {
        if (!updraft::fleet::Rights::may(*a, c))
        {
            return a->name() + " may not approve this";
        }
    }

    return {};
}

void PendingCommands::dropExpired(TimePoint now) const
{
    m_db.execute("DELETE FROM pending_commands WHERE expires <= ?", { Time::toIso(now) });
}

std::string PendingCommands::add(const Json& body, TimePoint now, std::string* id) const
{
    const std::string text = body["envelope"].dump();
    const auto env = CommandEnvelope::parse(text);

    if (!env || env->signatures.size() != 1)
    {
        return "expected a command envelope with its first approval";
    }

    std::string why;
    const auto decoded = CommandCodec::decode(env->payload, &why);

    if (!decoded)
    {
        return why;
    }

    if (!decoded->needsTwo)
    {
        return "the command is not made for two approvals";
    }

    if (decoded->inClear())
    {
        return "what it does has to be encrypted for its machines: this one could be read here";
    }

    if (decoded->sessionGrant())
    {
        return "a " + updraft::fleet::CommandCodec::actionName(decoded->action) +
               " session can't wait for a second approval"; // nor would it get a place at the relay
    }

    if (decoded->expires <= now)
    {
        return "command already expired";
    }

    if (why = AbilityStore(m_db).refusal(*decoded); !why.empty())
    {
        return why;
    }

    if (decoded->serial > updraft::fleet::CommandVerifier::highestAllowedSerial(now))
    {
        return "the command's serial is too far ahead of the clock: every machine would refuse it";
    }

    if (why = refusal(*env, *decoded, now); !why.empty())
    {
        return why;
    }

    dropExpired(now);

    const auto count = m_db.queryRow("SELECT COUNT(*) FROM pending_commands");
    if (count && count->integer(0) >= kMaxWaiting)
    {
        return "too many commands are waiting; approve or deny some";
    }

    if (!m_queue.acceptsMore())
    {
        return "too many stored commands; wait for some to expire";
    }

    // Its serial and id are taken in the queue too, so nothing can be in the way when the second signature comes.
    if (m_queue.taken(*decoded))
    {
        return "a command with this id or serial already exists";
    }

    if (!m_db.execute(
            "INSERT INTO pending_commands(id, serial, received, expires, envelope, account) VALUES (?,?,?,?,?,?)",
            {
                decoded->id, std::int64_t(decoded->serial), Time::toIso(now), Time::toIso(decoded->expires),
                env->dump(), decoded->account
            }))
    {
        return "a command with this id or serial already exists";
    }

    *id = decoded->id;

    return {};
}

std::string PendingCommands::envelope(const std::string& id) const
{
    const auto row = m_db.queryRow("SELECT envelope FROM pending_commands WHERE id = ?", { id });

    return row ? row->text(0) : std::string();
}

std::string PendingCommands::approve(const std::string& id, const Json& body, TimePoint now) const
{
    dropExpired(now);

    updraft::db::Transaction tx(m_db);
    const auto row = m_db.queryRow("SELECT envelope FROM pending_commands WHERE id = ?", { id });
    auto env = row ? CommandEnvelope::parse(row->text(0)) : std::nullopt;

    if (!env)
    {
        return "no such command is waiting (it may have expired, or been approved or denied)";
    }

    const auto raw = Crypto::fromBase64(body["signature"].asString(), Crypto::kSignatureBytes);
    const updraft::Signature second{ body["key"].asString(), raw.value_or(std::string()) };

    if (second.key == env->signatures.front().key)
    {
        return "that key approved it first; a different one must approve it second";
    }

    env->signatures.push_back(second);

    std::string why;
    const auto decoded = CommandCodec::decode(env->payload, &why);

    if (!decoded)
    {
        return why;
    }

    if (why = refusal(*env, *decoded, now); !why.empty())
    {
        return why;
    }

    if (why = m_queue.store(*env, now); !why.empty())
    {
        return why;
    }

    if (!m_db.execute("DELETE FROM pending_commands WHERE id = ?", { id }) || !tx.commit())
    {
        return "the server could not store it";
    }

    return {};
}

bool PendingCommands::deny(const std::string& id) const
{
    if (!m_db.queryRow("SELECT id FROM pending_commands WHERE id = ?", { id }))
    {
        return false;
    }

    return m_db.execute("DELETE FROM pending_commands WHERE id = ?", { id });
}

Json PendingCommands::list(TimePoint now) const
{
    dropExpired(now);

    Json out = Json::Array{};

    const auto rows = m_db.query("SELECT id, received, envelope FROM pending_commands ORDER BY serial");
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        out.push(Json()
                     .set("id", q.text(0))
                     .set("received", q.text(1))
                     .set("envelope", Json::parse(q.text(2)).value_or(Json())));
    }

    return Json().set("pending", std::move(out));
}
