#include "TrustDesk.h"

#include "updraft/base/Fs.h"
#include "updraft/model/Catalog.h"
#include "updraft/publish/ReleaseFolder.h"

#include <algorithm>
#include <set>

using updraft::Account;
using updraft::Trust;
using updraft::base::Time;
using updraft::certs::Renewal;
using updraft::certs::RenewalRound;
using updraft::certs::TrustEditor;
using updraft::publish::Destination;
using updraft::publish::PolicyPublisher;
using updraft::publish::TrustFiles;

namespace
{

constexpr std::size_t kMaxReleaseBytes = 12 * 1024 * 1024;

}

TrustDesk::Answer TrustDesk::no(int status, const std::string& why)
{
    return { status, updraft::base::Json().set("message", why).set("ok", false) };
}

bool TrustDesk::createTables() const
{
    return m_db.execute(
        "CREATE TABLE IF NOT EXISTS cert_requests (fingerprint TEXT PRIMARY KEY, account TEXT NOT NULL, request TEXT NOT NULL, who TEXT NOT NULL, asked TEXT NOT NULL)");
}

PolicyPublisher TrustDesk::folder() const
{
    Destination to;
    to.kind = Destination::Kind::Folder;
    to.folder = m_updates;

    return PolicyPublisher(to, {});
}

// This server's own requests are made anew each time: they are worked out from its keys.
std::vector<Renewal> TrustDesk::waiting(std::vector<std::string>* texts) const
{
    std::vector<std::string> all;

    for (const std::string& own : { m_approver.waiting(), m_automation.waiting() })
    {
        if (!own.empty())
        {
            all.push_back(own);
        }
    }

    const auto rows = m_db.query("SELECT request FROM cert_requests ORDER BY asked, fingerprint");
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        all.push_back(q.text(0));
    }

    std::vector<Renewal> out;

    const auto& file = m_trust.now().file();
    for (const std::string& text : all)
    {
        auto renewal = Renewal::parse(text, nullptr);

        if (!renewal || (file && file->holder(renewal->fingerprint())))
        {
            continue; // granted
        }

        out.push_back(std::move(*renewal));
        texts->push_back(text);
    }

    return out;
}

TrustDesk::Answer TrustDesk::round() const
{
    if (m_updates.empty())
    {
        return no(409, "This server hands out no updates (--updates), so there is no trust file here.");
    }

    const auto there = folder().trustFiles();

    if (!there)
    {
        return no(500, there.error().message);
    }

    RenewalRound round;
    round.json = there->json;
    round.signature = there->signature;
    round.roots = there->roots;
    round.requests = waiting(&round.texts);
    const auto& file = m_trust.now().file();
    std::vector<const Account*> concerned;

    for (const Renewal& one : round.requests)
    {
        if (const Account* account = file ? file->find(one.account()) : nullptr;
            account && std::ranges::find(concerned, account) == concerned.end())
        {
            concerned.push_back(account);
        }
    }

    if (!concerned.empty())
    {
        const auto wanted = [&](const std::string& json, const std::string& signature)
        {
            const auto matches = [&](const Account* a)
            {
                return TrustEditor::approvedBy(*a, { json, signature });
            };

            return std::ranges::any_of(concerned, matches);
        };

        for (auto& m : updraft::publish::ReleaseFolder::manifests(
                 m_updates, wanted, { RenewalRound::kMaxReleases, kMaxReleaseBytes }, &round.leftOut))
        {
            round.releases.push_back({ std::move(m.json), std::move(m.signature) });
        }
    }

    if (const auto catalog = concerned.empty() ? std::nullopt
                                               : updraft::base::Fs::readFile(m_updates + "/" + updraft::Catalog::kName,
                                                                             updraft::Catalog::kMaxBytes))
    {
        round.addGrants(*catalog);
    }

    return { 200, round.toJson().set("ok", true) };
}

TrustDesk::Answer TrustDesk::ask(const Json& body, const std::string& who, TimePoint now)
{
    std::string why = "expected {\"request\"}";
    const auto renewal = body["request"].isString() ? Renewal::parse(body["request"].asString(), &why) : std::nullopt;

    if (!renewal)
    {
        return no(400, why);
    }

    const Json done = Json().set("fingerprint", renewal->fingerprint()).set("ok", true);

    const auto& file = m_trust.now().file();
    if (file && file->holder(renewal->fingerprint()))
    {
        return { 200, Json(done).set("granted", true) };
    }

    const auto count = [this](const char* sql, const updraft::db::Params& p)
    {
        const auto rows = m_db.query(sql, p);

        return rows && !rows->empty() ? (*rows)[0].integer(0) : kInAll;
    };

    if (count("SELECT COUNT(*) FROM cert_requests WHERE fingerprint = ?", { renewal->fingerprint() }) > 0)
    {
        return { 200, done };
    }

    if (count("SELECT COUNT(*) FROM cert_requests WHERE who = ?", { who }) >= kPerPerson ||
        count("SELECT COUNT(*) FROM cert_requests", {}) >= kInAll)
    {
        return no(429, "Too many requests are waiting. Have them granted or taken back first.");
    }

    if (!m_db.execute(
            "INSERT INTO cert_requests(fingerprint, account, request, who, asked) VALUES (?,?,?,?,?)",
            { renewal->fingerprint(), renewal->account(), body["request"].asString(), who, Time::toIso(now) }))
    {
        return no(500, "the server could not keep the request");
    }

    m_audit.changed("certificate-asked", renewal->account(), Json().set("key", renewal->fingerprint()), now);
    return { 200, done };
}

TrustDesk::Answer TrustDesk::withdraw(const std::string& fingerprint, TimePoint now)
{
    const auto rows = m_db.query("SELECT account FROM cert_requests WHERE fingerprint = ?", { fingerprint });

    if (!rows || rows->empty())
    {
        return no(404, "There is no such request.");
    }

    const std::string account = (*rows)[0].text(0);

    if (!m_db.execute("DELETE FROM cert_requests WHERE fingerprint = ?", { fingerprint }))
    {
        return no(500, "the server could not remove the request");
    }

    m_audit.changed("request-removed", account, Json().set("key", fingerprint), now);
    return { 200, Json().set("ok", true) };
}

TrustDesk::Answer TrustDesk::publish(const Json& body, TimePoint now)
{
    if (m_updates.empty() || !m_trust.hasRoot())
    {
        return no(409, "This server needs --updates and --root to publish a trust file.");
    }

    const TrustFiles next
    {
        body["file"].asString(),
        body["signature"].asString(),
        body["roots"].asString()
    };

    const auto there = folder().trustFiles();

    if (!there)
    {
        return no(500, there.error().message);
    }

    if (*there == next)
    {
        return { 200, Json().set("serial", m_trust.now().serial()).set("ok", true) };
    }

    if (!body["base"].isString() || body["base"].asString() != there->seenAs())
    {
        return no(409, "Someone changed the trust file. Review it again.");
    }

    Trust checked = m_trust.now();
    std::string why;

    const Trust::Taken taken = checked.take(next.json, next.signature, &why, next.roots);
    if (taken != Trust::Taken::Changed)
    {
        why = why.empty() ? "it is not newer than the one known here" : why;
        m_audit.approvalRefused("trust file: " + why, now);
        return no(400, "That trust file was not taken: " + why + ".");
    }

    if (why = folder().publishTrust(next, *there); !why.empty())
    {
        return no(500, why);
    }

    m_audit.changed("trust-published", "serial " + std::to_string(checked.serial()),
                    Json().set("accounts", std::int64_t(checked.file()->accounts.size())), now);

    const auto rows = m_db.query("SELECT fingerprint FROM cert_requests");
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        if (checked.file()->holder(q.text(0)))
        {
            m_db.execute("DELETE FROM cert_requests WHERE fingerprint = ?", { q.text(0) });
        }
    }

    m_approver.tick(now);
    m_automation.tick(now);
    return { 200, Json().set("serial", checked.serial()).set("ok", true) };
}
