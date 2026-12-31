#include "CommandDrafts.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandDraft.h"

using updraft::base::Crypto;
using updraft::base::Json;
using updraft::base::Text;
using updraft::base::Time;
using updraft::fleet::CommandCodec;
using updraft::fleet::CommandDraft;

bool CommandDrafts::createTables(std::string* err) const
{
    const bool ok = m_db.execute(
        "CREATE TABLE IF NOT EXISTS command_drafts (id TEXT PRIMARY KEY, made TEXT NOT NULL, until TEXT NOT NULL, who TEXT NOT NULL, "
        "reason TEXT NOT NULL, payload TEXT NOT NULL, state TEXT NOT NULL, command TEXT NOT NULL)");

    if (!ok && err)
    {
        *err = m_db.lastError();
    }

    return ok;
}

// What is decided or too old keeps no script; later nothing of it is left.
void CommandDrafts::age(TimePoint now) const
{
    m_db.execute(
        "UPDATE command_drafts SET state = 'expired', payload = '', reason = '' WHERE state = 'waiting' AND until <= ?",
        { Time::toIso(now) });
    m_db.execute("DELETE FROM command_drafts WHERE state <> 'waiting' AND until <= ?",
                 { Time::toIso(now - std::chrono::days(kKeptDays)) });
}

std::string CommandDrafts::add(const Json& body, const std::string& by, TimePoint now, std::string* id) const
{
    age(now);

    const auto count = m_db.queryRow("SELECT COUNT(*) FROM command_drafts WHERE state = 'waiting'");

    if (!count)
    {
        return "the server could not read its drafts";
    }

    if (count->integer(0) >= kMaxWaiting)
    {
        return "too many drafts are waiting; a person has to look at some first";
    }

    const std::string reason = Text::trimmed(body["reason"].asString());

    if (reason.empty() || reason.size() > kMaxReason || Text::sanitizeUtf8(reason) != reason)
    {
        return "say why, in at most 1000 characters";
    }

    const auto minutes =
        body.contains("valid_minutes") ? body["valid_minutes"].integer() : std::optional<std::int64_t>(24 * 60);

    if (!minutes || *minutes < 1 || *minutes > CommandDraft::kMostMinutes)
    {
        return "valid_minutes: 1 to 43200";
    }

    const std::string name = "draft-" + Crypto::toHex(Crypto::randomBytes(16));
    std::string why;
    const auto draft = CommandDraft::read(body["command"], name, int(*minutes), now, &why);

    if (!draft)
    {
        return why;
    }

    if (!m_db.execute(
            "INSERT INTO command_drafts(id, made, until, who, reason, payload, state, command) VALUES (?,?,?,?,?,?,'waiting','')",
            {
                name, Time::toIso(now), Time::toIso(now + std::chrono::days(kDays)), by, reason,
                CommandCodec::encode(*draft)
            }))
    {
        return "the server could not store it";
    }

    *id = name;

    return {};
}

Json CommandDrafts::list(TimePoint now) const
{
    age(now);

    Json out = Json::Array{};

    const auto rows = m_db.query(
        "SELECT id, made, until, who, reason, payload FROM command_drafts WHERE state = 'waiting' ORDER BY made, id");
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        out.push(Json()
                     .set("id", q.text(0))
                     .set("made", q.text(1))
                     .set("until", q.text(2))
                     .set("by", q.text(3))
                     .set("reason", q.text(4))
                     .set("payload", q.text(5)));
    }

    return Json().set("drafts", std::move(out));
}

std::optional<Json> CommandDrafts::state(const std::string& id, TimePoint now) const
{
    age(now);

    const auto row = m_db.queryRow("SELECT state, command, until FROM command_drafts WHERE id = ?", { id });

    if (!row)
    {
        return std::nullopt;
    }

    Json json = Json().set("id", id).set("state", row->text(0));

    if (row->text(0) == "waiting")
    {
        json.set("until", row->text(2));
    }

    if (!row->text(1).empty())
    {
        json.set("command", row->text(1));
    }

    return json;
}

bool CommandDrafts::decide(const std::string& id, const char* state, const std::string& command, TimePoint now) const
{
    age(now);
    return m_db.execute(
               "UPDATE command_drafts SET state = ?, command = ?, payload = '', reason = '' WHERE id = ? AND state = 'waiting'",
               { state, command, id }) &&
           m_db.changes() == 1;
}
