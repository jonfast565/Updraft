#include "PendingCommands.h"

#include "updraft/base/Crypto.h"
#include "updraft/fleet/CommandEnvelope.h"
#include "updraft/fleet/CommandSigner.h"

using updraft::base::Crypto;
using updraft::base::Json;
using updraft::base::Time;
using updraft::base::TimePoint;
using updraft::fleet::CommandCodec;
using updraft::fleet::CommandEnvelope;
using updraft::fleet::CommandSignature;
using updraft::fleet::KeyFingerprint;

bool PendingCommands::createTables(std::string *err) const
{
    const bool ok = m_db.execute("CREATE TABLE IF NOT EXISTS pending_commands (id TEXT PRIMARY KEY, serial INTEGER NOT NULL UNIQUE, "
                                 "received TEXT NOT NULL, expires TEXT NOT NULL, envelope TEXT NOT NULL)");
    if (!ok && err) *err = m_db.lastError();
    return ok;
}

bool PendingCommands::genuine(const std::string &payload, const CommandSignature &s, const std::string &publicKeyBase64)
{
    const auto key = Crypto::fromBase64(publicKeyBase64, Crypto::kPublicKeyBytes);
    return key && KeyFingerprint::of(*key) == s.key && Crypto::verify(payload, s.signature, *key);
}

void PendingCommands::dropExpired(TimePoint now) const { m_db.execute("DELETE FROM pending_commands WHERE expires <= ?", {Time::toIso(now)}); }

std::string PendingCommands::add(const Json &body, TimePoint now, std::string *id) const
{
    const std::string text = body["envelope"].dump();
    const auto env = CommandEnvelope::parse(text);
    if (!env || !env->cosigned || env->signatures.size() != 1) return "expected a command envelope with its first signature";
    if (!genuine(env->payload, env->signatures.front(), body["public_key"].asString())) return "the signature is not that public key's";
    std::string why;
    const auto c = CommandCodec::decode(env->payload, &why);
    if (!c) return why;
    if (!c->cosign) return "the command is not made for two signatures";
    if (c->sessionGrant()) return "a " + updraft::fleet::CommandCodec::actionName(c->action) + " session can't wait for a second signature";   // nor would it get a place at the relay
    if (c->expires <= now) return "command already expired";
    if (c->serial > updraft::fleet::CommandVerifier::highestAllowedSerial(now)) return "the command's serial is too far ahead of the clock: every machine would refuse it";
    dropExpired(now);
    const auto count = m_db.queryRow("SELECT COUNT(*) FROM pending_commands");
    if (count && count->integer(0) >= kMaxWaiting) return "too many commands are waiting; approve or decline some";
    if (!m_queue.acceptsMore()) return "too many stored commands; wait for some to expire";
    // Its serial and id are taken in the queue too, so nothing can be in the way when the second signature comes.
    if (m_queue.taken(c->id, c->serial)) return "a command with this id or serial already exists";
    if (!m_db.execute("INSERT INTO pending_commands(id, serial, received, expires, envelope) VALUES (?,?,?,?,?)",
                      {c->id, std::int64_t(c->serial), Time::toIso(now), Time::toIso(c->expires), env->dump()}))
        return "a command with this id or serial already exists";
    *id = c->id;
    return {};
}

std::string PendingCommands::envelope(const std::string &id) const
{
    const auto row = m_db.queryRow("SELECT envelope FROM pending_commands WHERE id = ?", {id});
    return row ? row->text(0) : std::string();
}

std::string PendingCommands::cosign(const std::string &id, const Json &body, TimePoint now) const
{
    dropExpired(now);
    updraft::db::Transaction tx(m_db);
    const auto row = m_db.queryRow("SELECT envelope FROM pending_commands WHERE id = ?", {id});
    auto env = row ? CommandEnvelope::parse(row->text(0)) : std::nullopt;
    if (!env) return "no such command is waiting (it may have expired, or been approved or declined)";
    const auto raw = Crypto::fromBase64(body["signature"].asString(), Crypto::kSignatureBytes);
    const CommandSignature second{body["key"].asString(), raw.value_or(std::string())};
    if (second.key == env->signatures.front().key) return "that key signed it first; a different one must sign it second";
    if (!genuine(env->payload, second, body["public_key"].asString())) return "the signature is not that public key's, or not for this command";
    env->signatures.push_back(second);
    if (std::string why = m_queue.store(*env, now); !why.empty()) return why;
    if (!m_db.execute("DELETE FROM pending_commands WHERE id = ?", {id}) || !tx.commit()) return "the server could not store it";
    return {};
}

bool PendingCommands::decline(const std::string &id) const
{
    if (!m_db.queryRow("SELECT id FROM pending_commands WHERE id = ?", {id})) return false;
    return m_db.execute("DELETE FROM pending_commands WHERE id = ?", {id});
}

Json PendingCommands::list(TimePoint now) const
{
    dropExpired(now);
    Json out = Json::Array{};
    const auto rows = m_db.query("SELECT id, received, envelope FROM pending_commands ORDER BY serial");
    for (const updraft::db::Row &q : rows ? *rows : updraft::db::Rows{})
        out.push(Json().set("id", q.text(0)).set("received", q.text(1)).set("envelope", Json::parse(q.text(2)).value_or(Json())));
    return Json().set("pending", std::move(out));
}
