#include "OwnKey.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/certs/Renewal.h"
#include "updraft/secret_store/FileStore.h"

#include <algorithm>
#include <iostream>

using updraft::Account;
using updraft::AccountCertificate;
using updraft::KeyFingerprint;
using updraft::base::Crypto;
using updraft::base::Fs;
using updraft::base::Json;
using updraft::base::Time;
using updraft::certs::Renewal;
using updraft::keys::KeyRing;

namespace
{

constexpr std::size_t kMaxNames = 4096;

std::string newKey()
{
    return Crypto::generateKeyPair().secretKey;
}

}

bool OwnKey::apart(const std::string& folder, const std::string& other)
{
    std::error_code ec;
    const auto real = [&ec](const std::string& p)
    {
        return std::filesystem::weakly_canonical(Fs::path(Fs::absolutePath(p)), ec);
    };

    const auto a = real(folder), b = real(other);
    const auto inside = [](const std::filesystem::path& what, const std::filesystem::path& where)
    {
        return std::mismatch(where.begin(), where.end(), what.begin(), what.end()).first == where.end();
    };

    return !inside(a, b) && !inside(b, a);
}

bool OwnKey::start(const Options& o, TimePoint now, std::string* err)
{
    auto store = updraft::secret_store::FileStore::open(o.keys, err);

    if (!store)
    {
        return false;
    }

    m_folder = o.keys;
    m_ring = std::make_unique<KeyRing>(std::move(store), m_folder + "/keys.json");
    m_ring->all(err);

    if (!err->empty())
    {
        return false;
    }

    Names n = names();
    const auto mine = m_ring->approver();
    // Another name than last time, and nobody knows the key there is: it may have been given up for a reason, so it gets no second chance.
    const bool fresh = !mine || (n.askedAs != o.account && !listed(mine->publicKey));

    if (fresh && (!m_ring->add(newKey(), err)))
    {
        return false;
    }

    if (fresh)
    {
        n.account = o.account;
    }

    n.askedAs = o.account;

    if (!keep(n))
    {
        *err = "can't write to " + m_folder;
        return false;
    }

    tick(now);
    return true;
}

std::string OwnKey::toCompare(const std::string& request)
{
    const auto r = Renewal::parse(request, nullptr);

    if (!r)
    {
        return {};
    }

    return "note: " + r->account() +
           " waits for its certificate. Whoever grants it may need this fingerprint: " + r->fingerprint() + "\n";
}

OwnKey::Names OwnKey::names() const
{
    const auto text = Fs::readFile(m_folder + "/account.json", kMaxNames);
    const Json o = text ? Json::parse(*text).value_or(Json()) : Json();
    return { o["asked_as"].asString(), o["account"].asString(), o["next"].asString() };
}

bool OwnKey::keep(const Names& n) const
{
    return Fs::writeFileAtomic(m_folder + "/account.json",
                               Json().set("asked_as", n.askedAs).set("account", n.account).set("next", n.next).dump(1) +
                                   "\n",
                               Fs::Access::Private, nullptr);
}

const Account* OwnKey::listed(const std::string& publicKey) const
{
    const auto& file = m_trust.now().file();
    return file ? file->holder(KeyFingerprint::of(publicKey)) : nullptr;
}

const Account* OwnKey::account() const
{
    const auto key = active();
    return key ? listed(key->publicKey) : nullptr;
}

// One key waits at a time. The name is written first: a key without one would be asked for in the wrong name.
bool OwnKey::prepare(const std::string& id, std::string* why)
{
    if (const auto next = m_ring->next(); next && !m_ring->remove(next->publicKey, why))
    {
        return false;
    }

    Names n = names();
    n.next = id;

    if (!keep(n))
    {
        *why = "can't write to " + m_folder;
        return false;
    }

    return m_ring->addNext(newKey(), why);
}

void OwnKey::tick(TimePoint now)
{
    if (!on())
    {
        return;
    }

    m_problem.clear();

    if (const auto next = m_ring->next(); next && listed(next->publicKey))
    {
        Names n = names();
        if (m_ring->activateNext(&m_problem))
        {
            n.account = n.next;
            n.next.clear();
            keep(n);
            m_audit.changed(m_events.renewed, listed(next->publicKey)->id,
                            Json().set("key", KeyFingerprint::of(next->publicKey)), now);
        }
    }

    const auto key = m_ring->approver();
    const Account* me = key ? listed(key->publicKey) : nullptr;

    if (!me)
    {
        return;
    }

    const std::string fingerprint = KeyFingerprint::of(key->publicKey);
    const auto c = std::find_if(me->certificates.begin(), me->certificates.end(),
                                [&](const AccountCertificate& x)
                                {
                                    return KeyFingerprint::of(x.key) == fingerprint;
                                });
    if (!m_ring->next() && c != me->certificates.end() && now >= c->until - me->renewBefore())
    {
        prepare(me->id, &m_problem);
    }
}

std::string OwnKey::waiting() const
{
    if (!on())
    {
        return {};
    }

    const Names n = names();
    const auto key = m_ring->approver(), next = m_ring->next();

    if (next)
    {
        const std::string present =
            n.next == n.account || (key && listed(key->publicKey) && listed(key->publicKey)->id == n.next)
                ? m_ring->secretOf(key->publicKey).key
                : std::string();
        return Renewal::make(n.next, m_ring->secretOf(next->publicKey).key, present);
    }

    if (!key || listed(key->publicKey))
    {
        return {};
    }

    const auto& file = m_trust.now().file();
    const bool gone = file && (std::find(file->revoked.begin(), file->revoked.end(), n.account) != file->revoked.end());
    return gone ? std::string() : Renewal::make(n.account, m_ring->secretOf(key->publicKey).key, {});
}

Json OwnKey::state(const std::string& other) const
{
    const Names n = names();
    const auto key = m_ring->approver(), next = m_ring->next();
    const Account* me = account();
    Json o = Json()
                 .set("account", me ? me->id : n.account)
                 .set("fingerprint", key ? KeyFingerprint::of(key->publicKey) : std::string());
    std::string problem = m_problem;

    if (problem.empty() && !me)
    {
        problem =
            waiting().empty() ? "this server's account was revoked: give it a new key" : "it waits for its certificate";
    }

    if (me)
    {
        o.set("until", Time::toIso(me->until()));
    }

    if (next)
    {
        o.set("next", Json().set("account", n.next).set("fingerprint", KeyFingerprint::of(next->publicKey)));
    }

    return o.set("problem", problem.empty() ? other : problem);
}

OwnKey::Answer OwnKey::replace(const std::string& newId, TimePoint now)
{
    const auto& file = m_trust.now().file();
    const bool used = file && (file->find(newId) ||
                               std::find(file->revoked.begin(), file->revoked.end(), newId) != file->revoked.end());
    if (!Account::validId(newId) || used)
    {
        return
        {
            400, Json().set("message", used ? "That name was used before. Choose another one."
                                            : "That can't be the name of an account.")
        };
    }

    std::string why;
    if (!prepare(newId, &why))
    {
        return { 500, Json().set("message", why) };
    }

    m_audit.changed(m_events.replaced, newId, Json().set("key", KeyFingerprint::of(m_ring->next()->publicKey)), now);
    std::cerr << toCompare(waiting());
    return { 200, Json().set("ok", true) };
}
