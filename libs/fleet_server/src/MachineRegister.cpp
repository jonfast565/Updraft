#include "MachineRegister.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/certs/Certificate.h"
#include "updraft/db/Transaction.h"
#include "updraft/model/Account.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/model/KeyFingerprint.h"

#include <algorithm>

using updraft::EnrollCode;
using updraft::KeyFingerprint;
using updraft::MachineKey;
using updraft::MachineProof;
using updraft::base::Crypto;
using updraft::base::Text;
using updraft::base::Time;
using updraft::certs::Certificate;

namespace
{

constexpr const char* kColumns =
    "machine, key, before_key, access, code, check_value, chain, vouch, certificate, enrolled, asked, ledger";
constexpr std::size_t kMaxVouch = 8192;
constexpr std::size_t kMaxCertificate = 8192;
constexpr std::size_t kMaxLabel = 60;

bool hash(const std::string& s)
{
    return KeyFingerprint::valid(s);
} // 64 hex digits as well

}

MachineRegister::Json MachineRegister::note(const std::string& why, const std::string& code)
{
    auto o = updraft::base::Json().set("message", why).set("ok", false);

    return code.empty() ? o : o.set("code", code);
}

// The tables keep their first spelling, "enrol": every server has them, and one of them says which server it is.
bool MachineRegister::createTables(updraft::db::Database& db)
{
    return db.execute(
               "CREATE TABLE IF NOT EXISTS enrol_codes (hash TEXT PRIMARY KEY, label TEXT NOT NULL, who TEXT NOT NULL, machine TEXT NOT NULL, uses BIGINT NOT NULL, "
               "used BIGINT NOT NULL, until TEXT NOT NULL, old BIGINT NOT NULL, made TEXT NOT NULL)") &&
           db.execute(
               "CREATE TABLE IF NOT EXISTS enrolled_machines (machine TEXT PRIMARY KEY, key TEXT NOT NULL, before_key TEXT NOT NULL, access TEXT NOT NULL, code TEXT NOT NULL, "
               "check_value TEXT NOT NULL, chain TEXT NOT NULL, vouch TEXT NOT NULL, certificate TEXT NOT NULL, enrolled TEXT NOT NULL, asked TEXT NOT NULL, ledger TEXT NOT NULL)") &&
           db.execute("CREATE TABLE IF NOT EXISTS enrol_realm (one BIGINT PRIMARY KEY, realm TEXT NOT NULL)");
}

bool MachineRegister::open(std::string* err)
{
    const bool made = createTables(m_db);

    // on older databases; fails harmlessly when it exists
    m_db.execute("ALTER TABLE enrol_codes ADD COLUMN root_check TEXT");
    m_db.execute("ALTER TABLE enrol_codes ADD COLUMN server_account TEXT");
    m_db.execute("ALTER TABLE enrol_codes ADD COLUMN server_check TEXT");

    const bool ok =
        made && m_db.execute("INSERT INTO enrol_realm(one, realm) VALUES (1, ?) ON CONFLICT(one) DO NOTHING",
                             { Crypto::toHex(Crypto::randomBytes(16)) });
    const auto realm = ok ? m_db.queryRow("SELECT realm FROM enrol_realm WHERE one = 1") : std::nullopt;
    if (realm)
    {
        m_realm = realm->text(0);
    }

    if (m_realm.empty() && err)
    {
        *err = "the machine register: " + m_db.lastError();
    }

    return !m_realm.empty();
}

std::optional<MachineRegister::Row> MachineRegister::row(const std::string& machine) const
{
    const auto row =
        m_db.queryRow(std::string("SELECT ") + kColumns + " FROM enrolled_machines WHERE machine = ?", { machine });

    if (!row)
    {
        return std::nullopt;
    }

    Row otherRow
    {
        row->text(0),
        Crypto::fromBase64(row->text(1), Crypto::kPublicKeyBytes).value_or(""),
        Crypto::fromBase64(row->text(2), Crypto::kPublicKeyBytes).value_or(""),
        row->text(3),
        row->text(4),
        row->text(5),
        row->text(6),
        row->text(7),
        row->text(8),
        row->text(9),
        row->text(10),
        {}
    };

    otherRow.ledger = ProofLedger::fromJson(Json::parse(row->text(11)).value_or(Json()));
    return otherRow;
}

bool MachineRegister::save(const Row& r) const
{
    return m_db.execute(
        "INSERT INTO enrolled_machines(machine, key, before_key, access, code, check_value, chain, vouch, certificate, enrolled, asked, ledger) VALUES (?,?,?,?,?,?,?,?,?,?,?,?) "
        "ON CONFLICT(machine) DO UPDATE SET key = excluded.key, before_key = excluded.before_key, access = excluded.access, code = excluded.code, check_value = excluded.check_value, "
        "chain = excluded.chain, vouch = excluded.vouch, certificate = excluded.certificate, enrolled = excluded.enrolled, asked = excluded.asked, ledger = excluded.ledger",
        {
            r.machine, Crypto::toBase64(r.key), r.before.empty() ? std::string() : Crypto::toBase64(r.before), r.access,
            r.code, r.check, r.chain, r.vouch, r.certificate, r.enrolled, r.asked, r.ledger.toJson().dump()
        });
}

MachineRegister::Admission MachineRegister::admit(const updraft::http::Request& r, TimePoint now)
{
    const auto no = [&](int status, const char* code, const std::string& why)
    {
        m_audit.requestRefused(AuditLog::Refusal::Machine, r.path, why, now);

        return Admission
        {
            {},
            { status, note(why, code) }
        };
    };

    const auto proof = MachineProof::parse(r.header("authorization"));

    if (!proof)
    {
        return no(401, "not-enrolled", "this machine has to join the fleet first (updraftd enroll)");
    }

    auto known = row(proof->machine);

    if (!known)
    {
        return no(401, "not-enrolled", "this machine has to join the fleet first (updraftd enroll)");
    }

    const MachineProof::Request sent
    {
        r.method,
        r.path,
        r.body
    };

    const bool present = proof->by(known->key, sent, m_realm);

    if (!present && (known->before.empty() || !proof->by(known->before, sent, m_realm)))
    {
        return no(401, "wrong-key", "the request is not signed with this machine's key");
    }

    if (known->access == "copied")
    {
        return no(403, "copied", "another copy of this machine uses the same key: both have to join again");
    }

    if (known->access != "open")
    {
        return no(403, "shut-out", "this machine was shut out");
    }

    const auto verdict = known->ledger.take(proof->run, proof->counter);

    if (verdict == ProofLedger::Verdict::Behind)
    {
        return { {}, { 409, note("a later request was here already", "behind").set("next", known->ledger.next()) } };
    }

    if (verdict == ProofLedger::Verdict::Seen)
    {
        return no(409, "seen", "this request was here already");
    }

    if (verdict == ProofLedger::Verdict::Copied)
    {
        known->access = "copied";
        save(*known);
        m_audit.changed("machine-copied", known->machine, Json(Json::Object{}), now);
        return no(403, "copied", "another copy of this machine uses the same key: both have to join again");
    }

    if (present)
    {
        known->before.clear();
    }

    if (!save(*known))
    {
        return { {}, { 500, note("the server could not note this request") } };
    }

    return { known->machine, { 200, Json() } };
}

std::string MachineRegister::offerRun(const std::string& machine)
{
    auto currentRow = row(machine);
    const std::string run = Crypto::toHex(Crypto::randomBytes(8));

    if (!currentRow)
    {
        return {};
    }

    currentRow->ledger.offer(run);
    return save(*currentRow) ? run : std::string();
}

bool MachineRegister::isOpen(const std::string& machine) const
{
    const auto row = m_db.queryRow("SELECT access FROM enrolled_machines WHERE machine = ?", { machine });

    return row && row->text(0) == "open";
}

// One statement decides, so two machines never share the last use.
bool MachineRegister::use(const std::string& code, TimePoint now) const
{
    return m_db.execute("UPDATE enrol_codes SET used = used + 1 WHERE hash = ? AND used < uses AND until > ?",
                        { code, Time::toIso(now) }) &&
           m_db.changes() == 1;
}

std::string MachineRegister::certify(Row* r, TimePoint now)
{
    const auto made = m_approver.certifyMachine(r->machine, r->key, { now, now + kLasts }, now);

    if (made)
    {
        r->certificate = Crypto::toBase64(made->der());
    }

    return made ? r->certificate : std::string();
}

MachineRegister::Answer MachineRegister::notLetIn(int status, const char* code, const std::string& why, TimePoint now)
{
    m_audit.requestRefused(AuditLog::Refusal::Machine, "/v1/enroll", why, now);
    return { status, note(why, code) };
}

MachineRegister::Answer MachineRegister::enroll(const Json& body, TimePoint now)
{
    std::string why;
    const auto open = Crypto::fromBase64(body["code"].asString(), EnrollCode::kHalf);
    const auto statement = MachineKey::parse(body["statement"].asString(), &why);

    const std::string& check = body["check"].asString();
    if (!open || !statement || !hash(check))
    {
        return notLetIn(400, "malformed", why.empty() ? "expected {\"code\", \"statement\", \"check\"}" : why, now);
    }

    const std::string code = EnrollCode::hashOf(*open);
    const auto known = m_db.queryRow("SELECT machine FROM enrol_codes WHERE hash = ? AND used < uses AND until > ?",
                                     { code, Time::toIso(now) });

    const std::string& machine = statement->machine();
    auto before = row(machine);

    // The answer got lost: the same machine, code and key once more.
    if (before && before->key == statement->key() && before->code == code && before->access == "open")
    {
        return { 200, Json().set("realm", m_realm).set("certificate", before->certificate).set("ok", true) };
    }

    if (!known)
    {
        return notLetIn(403, "code", "this code was used up, has ended, or was never made here", now);
    }

    if (const std::string only = known->text(0); !only.empty() && only != machine)
    {
        return notLetIn(403, "code", "this code is for another machine", now);
    }

    if (before && before->access != "again")
    {
        // or whoever has any code could take another machine's place
        before->asked = Time::toIso(now);
        save(*before);
        return notLetIn(409, "known",
                        before->access == "shut" ? "this machine was shut out"
                                                 : "this machine is here already: an admin has to let it join again",
                        now);
    }

    return join(*statement, code, body, now);
}

MachineRegister::Answer MachineRegister::join(const MachineKey& statement, const std::string& code, const Json& body,
                                              TimePoint now)
{
    updraft::db::Transaction tx(m_db);

    if (!tx.started() || !use(code, now))
    {
        return notLetIn(403, "code", "this code was used up, has ended, or was never made here", now);
    }

    Row joined
    {
        statement.machine(),
        statement.key(),
        {},
        "open",
        code,
        body["check"].asString(),
        Json(Json::Array{ body["statement"] }).dump(),
        {},
        {},
        Time::toIso(now),
        {},
        {}
    };

    certify(&joined, now);

    if (!save(joined) || !tx.commit())
    {
        return { 500, note("the server could not save this machine") };
    }

    m_audit.changed("machine-enrolled", joined.machine, Json().set("key", KeyFingerprint::of(joined.key)), now);
    return { 200, Json().set("realm", m_realm).set("certificate", joined.certificate).set("ok", true) };
}

MachineRegister::Answer MachineRegister::renew(const std::string& machine, const Json& body, TimePoint now)
{
    std::string why;
    const auto next = MachineKey::parse(body["statement"].asString(), &why);
    auto currentRow = row(machine);

    if (!next || !currentRow || next->machine() != machine)
    {
        return { 400, note(why.empty() ? "expected this machine's own statement" : why) };
    }

    if (next->key() == currentRow->key)
    {
        return { 200, Json().set("certificate", currentRow->certificate).set("ok", true) }; // the answer got lost
    }

    Json chain = Json::parse(currentRow->chain).value_or(Json(Json::Array{}));

    // The present key was never used: the machine stopped on the way, and made another one after the key before it.
    const bool instead = !currentRow->before.empty() && next->follows(currentRow->before);

    if (!instead && !next->follows(currentRow->key))
    {
        return { 403, note("the new key is not signed with the present one", "wrong-key") };
    }

    Json::Array links = chain.array();

    if (instead && !links.empty())
    {
        links.pop_back();
    }

    if (links.size() >= MachineKey::kMaxChain)
    {
        links.erase(links.begin());
    }

    links.push_back(body["statement"]);

    if (!instead)
    {
        currentRow->before = currentRow->key;
    }

    currentRow->key = next->key();
    currentRow->chain = Json(std::move(links)).dump();
    currentRow->certificate.clear();
    certify(&*currentRow, now);

    if (!save(*currentRow))
    {
        return { 500, note("the server could not save the new key") };
    }

    m_audit.changed("machine-renewed", machine, Json().set("key", KeyFingerprint::of(currentRow->key)), now);
    return { 200, Json().set("certificate", currentRow->certificate).set("ok", true) };
}

std::string MachineRegister::freshCertificate(const std::string& machine, TimePoint now)
{
    auto currentRow = row(machine);
    const auto until = m_approver.machinesUntil(now); // no certificate outlasts the server's own

    if (!currentRow || !until)
    {
        return {};
    }

    const auto der = Crypto::fromBase64Up(currentRow->certificate, kMaxCertificate);
    const auto has = der ? Certificate::parse(*der, nullptr) : std::nullopt;
    const bool good = has && m_approver.issued(*has, now) &&
                      std::min(*until, now + kLasts) < has->until() + std::chrono::hours(24 * 7);
    if (good || certify(&*currentRow, now).empty() || !save(*currentRow))
    {
        return {};
    }

    return currentRow->certificate;
}

MachineRegister::Json MachineRegister::shown(const updraft::db::Row& q)
{
    Json json = Json()
                    .set("machine", q.text(0))
                    .set("key", q.text(1))
                    .set("access", q.text(3))
                    .set("code", q.text(4))
                    .set("check", q.text(5))
                    .set("chain", Json::parse(q.text(6)).value_or(Json(Json::Array{})));

    json.set("vouch", q.text(7)).set("certificate", q.text(8)).set("enrolled", q.text(9));
    return q.text(10).empty() ? json : json.set("asked", q.text(10));
}

std::optional<MachineRegister::Json> MachineRegister::entry(const std::string& machine) const
{
    const auto row =
        m_db.queryRow(std::string("SELECT ") + kColumns + " FROM enrolled_machines WHERE machine = ?", { machine });

    return row ? std::optional(shown(*row)) : std::nullopt;
}

MachineRegister::Answer MachineRegister::list(TimePoint now) const
{
    Json codes = Json::Array{};
    Json machines = Json::Array{};
    const auto answer = m_db.query(
        "SELECT hash, label, who, machine, uses, used, until, old, made FROM enrol_codes ORDER BY made DESC, hash");
    const auto otherAnswer = m_db.query(std::string("SELECT ") + kColumns + " FROM enrolled_machines ORDER BY machine");

    if (!answer || !otherAnswer)
    {
        return { 500, note("the server could not read its machines") };
    }

    for (const auto& q : *answer)
    {
        Json json = Json()
                        .set("hash", q.text(0))
                        .set("label", q.text(1))
                        .set("who", q.text(2))
                        .set("uses", q.integer(4))
                        .set("used", q.integer(5))
                        .set("until", q.text(6))
                        .set("made", q.text(8));

        if (!q.text(3).empty())
        {
            json.set("machine", q.text(3));
        }

        if (q.integer(7))
        {
            json.set("old", true);
        }

        codes.push(json.set("ended", q.text(6) <= Time::toIso(now) || q.integer(5) >= q.integer(4)));
    }

    for (const auto& q : *otherAnswer)
    {
        machines.push(shown(q));
    }

    return { 200, Json().set("codes", codes).set("machines", machines).set("ok", true) };
}

MachineRegister::Answer MachineRegister::addCode(const Json& body, const std::string& who, TimePoint now)
{
    const std::string& text = body["hash"].asString();
    const std::string& label = body["label"].asString();
    const std::string& machine = body["machine"].asString();
    const auto uses = body["uses"].integer();
    const auto until = Time::parseIso(body["until"].asString());

    if (!hash(text) || !uses || *uses < 1 || *uses > kMostUses || !until || *until <= now ||
        *until > now + kLongestCode)
    {
        return { 400, note("a code needs a hash, 1 to 10000 uses and an end within a year") };
    }

    if (Text::utf16Length(label) > kMaxLabel || label.find('\n') != std::string::npos)
    {
        return { 400, note("a code's name is one line of at most 60 characters") };
    }

    const std::string& root = body["root"].asString();

    if (!root.empty() && !hash(root))
    {
        return { 400, note("a code's word for the root is 64 hex digits") };
    }

    const std::string& server = body["server"]["account"].asString();
    const std::string& serverCheck = body["server"]["check"].asString();

    if (body.contains("server") && (!updraft::Account::validId(server) || !hash(serverCheck)))
    {
        return { 400, note("a code's word for the server is its account and 64 hex digits") };
    }

    if (!machine.empty() && !MachineKey::validId(machine))
    {
        return { 400, note("that is not a machine's id") };
    }

    const bool old = body["old"].asBool();

    if (old && *uses != 1)
    {
        return { 400, note("a code for an old system is for one machine: its key is made from it") };
    }

    const auto count = m_db.scalar("SELECT COUNT(*) FROM enrol_codes");

    m_db.execute("DELETE FROM enrol_codes WHERE until < ?", { Time::toIso(now - std::chrono::hours(90 * 24)) });

    if (const auto* number = count ? std::get_if<std::int64_t>(&*count) : nullptr; number && *number >= kMostCodes)
    {
        return { 409, note("there are too many codes: remove some first") };
    }

    const bool ok = m_db.execute(
        "INSERT INTO enrol_codes(hash, label, who, machine, uses, used, until, old, made, root_check, server_account, server_check) VALUES (?,?,?,?,?,0,?,?,?,?,?,?) ON CONFLICT(hash) DO NOTHING",
        {
            text, label, who, machine, *uses, Time::toIso(*until), std::int64_t(old), Time::toIso(now), root, server,
            serverCheck
        });
    if (!ok || m_db.changes() != 1)
    {
        return { 409, note("the server could not save this code") };
    }

    m_audit.changed("enroll-code-made", text.substr(0, 12), Json().set("uses", *uses).set("until", Time::toIso(*until)),
                    now);
    return { 200, Json().set("ok", true) };
}

std::vector<std::string> MachineRegister::openCodes(TimePoint now) const
{
    std::vector<std::string> hashes;

    const auto rows = m_db.query("SELECT hash FROM enrol_codes WHERE until > ?", { Time::toIso(now) });

    if (!rows)
    {
        return hashes;
    }

    for (const auto& row : *rows)
    {
        hashes.push_back(row.text(0));
    }

    return hashes;
}

std::optional<MachineRegister::Vouched> MachineRegister::vouchedBy(const std::string& h, TimePoint now) const
{
    const auto row =
        m_db.queryRow("SELECT root_check, server_account, server_check FROM enrol_codes WHERE hash = ? AND until > ?",
                      { h, Time::toIso(now) });

    return row ? std::optional(Vouched
    {
        row->text(0),
        row->text(1),
        row->text(2)
    }) : std::nullopt;
}

MachineRegister::Answer MachineRegister::removeCode(const std::string& h, TimePoint now)
{
    if (!hash(h) || !m_db.execute("DELETE FROM enrol_codes WHERE hash = ?", { h }) || m_db.changes() != 1)
    {
        return { 404, note("there is no such code") };
    }

    m_audit.changed("enroll-code-removed", h.substr(0, 12), Json(Json::Object{}), now);
    return { 200, Json().set("ok", true) };
}

MachineRegister::Answer MachineRegister::vouch(const std::string& machine, const Json& body, TimePoint now)
{
    auto currentRow = row(machine);
    const std::string& text = body["vouch"].asString();

    if (!currentRow)
    {
        return { 404, note("this machine has not joined") };
    }

    if (text.empty() || text.size() > kMaxVouch || !Json::parse(text))
    {
        return { 400, note("expected {\"vouch\"}") };
    }

    currentRow->vouch = text; // consoles check it; here it is only kept

    if (!save(*currentRow))
    {
        return { 500, note("the server could not save this") };
    }

    m_audit.changed("machine-vouched", machine, Json().set("key", KeyFingerprint::of(currentRow->key)), now);
    return { 200, Json().set("ok", true) };
}

MachineRegister::Answer MachineRegister::access(const std::string& machine, const Json& body, TimePoint now)
{
    const std::string& want = body["access"].asString();
    auto currentRow = row(machine);

    if (!currentRow)
    {
        return { 404, note("this machine has not joined") };
    }

    if (want != "open" && want != "shut" && want != "again")
    {
        return { 400, note("access is open, shut or again") };
    }

    if (want == "open" && currentRow->access == "copied")
    {
        return { 409, note("two machines have this key: let it join again instead") };
    }

    currentRow->access = want;
    currentRow->asked.clear();

    if (!save(*currentRow))
    {
        return { 500, note("the server could not save this") };
    }

    m_audit.changed("machine-access", machine, Json().set("access", want), now);
    return { 200, Json().set("ok", true) };
}

void MachineRegister::forget(const std::string& machine) const
{
    m_db.execute("DELETE FROM enrolled_machines WHERE machine = ?", { machine });
}
