#include "OwnKey.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/certs/Renewal.h"
#include "updraft/model/KeyFingerprint.h"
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

}

std::string OwnKey::newKey()
{
    return Crypto::generateKeyPair().secretKey;
}

bool OwnKey::apart(const std::string& folder, const std::string& other)
{
    std::error_code ec;

    const auto real = [&ec](const std::string& p)
    {
        return std::filesystem::weakly_canonical(Fs::path(Fs::absolutePath(p)), ec);
    };

    const auto currentReal = real(folder);
    const auto otherReal = real(other);

    const auto inside = [](const std::filesystem::path& what, const std::filesystem::path& where)
    {
        return std::mismatch(where.begin(), where.end(), what.begin(), what.end()).first == where.end();
    };

    return !inside(currentReal, otherReal) && !inside(otherReal, currentReal);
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

    Names currentNames = names();
    const auto mine = m_ring->approver();

    // Another name than last time, and nobody knows the key there is: it may have been given up for a reason, so it
    // gets no second chance.
    const bool fresh = !mine || (currentNames.askedAs != o.account && !listed(mine->publicKey));

    if (fresh && (!m_ring->add(newKey(), err)))
    {
        return false;
    }

    if (fresh)
    {
        currentNames.account = o.account;
    }

    currentNames.askedAs = o.account;

    if (!keep(currentNames))
    {
        *err = "can't write to " + m_folder;

        return false;
    }

    tick(now);
    return true;
}

std::string OwnKey::toCompare(const std::string& request)
{
    const auto renewal = Renewal::parse(request, nullptr);

    if (!renewal)
    {
        return {};
    }

    return "note: " + renewal->account() +
           " waits for its certificate. Whoever grants it may need this fingerprint: " + renewal->fingerprint() + "\n";
}

OwnKey::Names OwnKey::names() const
{
    const auto text = Fs::readFile(m_folder + "/account.json", kMaxNames);
    const Json parsed = text ? Json::parse(*text).value_or(Json()) : Json();

    return { parsed["asked_as"].asString(), parsed["account"].asString(), parsed["next"].asString() };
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

std::string OwnKey::name() const
{
    const Account* me = account();

    return me ? me->id : names().account;
}

// One key waits at a time. The name is written first: a key without one would be asked for in the wrong name.
bool OwnKey::prepare(const std::string& id, std::string* why)
{
    if (const auto next = m_ring->next(); next && !m_ring->remove(next->publicKey, why))
    {
        return false;
    }

    Names currentNames = names();
    currentNames.next = id;

    if (!keep(currentNames))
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
        Names currentNames = names();
        if (m_ring->activateNext(&m_problem))
        {
            currentNames.account = currentNames.next;
            currentNames.next.clear();
            keep(currentNames);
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

    const auto matches = [&](const AccountCertificate& x)
    {
        return KeyFingerprint::of(x.key) == fingerprint;
    };

    const auto found = std::ranges::find_if(me->certificates, matches);
    if (!m_ring->next() && found != me->certificates.end() && now >= found->until - me->renewBefore())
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

    const Names currentNames = names();
    const auto key = m_ring->approver();

    const auto next = m_ring->next();
    if (next)
    {
        const std::string present =
            currentNames.next == currentNames.account ||
                    (key && listed(key->publicKey) && listed(key->publicKey)->id == currentNames.next)
                ? m_ring->secretOf(key->publicKey).key
                : std::string();

        return Renewal::make(currentNames.next, m_ring->secretOf(next->publicKey).key, present);
    }

    if (!key || listed(key->publicKey))
    {
        return {};
    }

    const auto& file = m_trust.now().file();
    const bool gone = file && (std::ranges::find(file->revoked, currentNames.account) != file->revoked.end());

    return gone ? std::string() : Renewal::make(currentNames.account, m_ring->secretOf(key->publicKey).key, {});
}

Json OwnKey::state(const std::string& other) const
{
    const Names currentNames = names();
    const auto key = m_ring->approver();
    const auto next = m_ring->next();
    const Account* me = account();
    Json json =
        Json().set("account", name()).set("fingerprint", key ? KeyFingerprint::of(key->publicKey) : std::string());
    std::string problem = m_problem;

    if (problem.empty() && !me)
    {
        problem =
            waiting().empty() ? "this server's account was revoked: give it a new key" : "it waits for its certificate";
    }

    if (me)
    {
        json.set("until", Time::toIso(me->until()));
    }

    if (next)
    {
        json.set("next",
                 Json().set("account", currentNames.next).set("fingerprint", KeyFingerprint::of(next->publicKey)));
    }

    return json.set("problem", problem.empty() ? other : problem);
}

OwnKey::Answer OwnKey::replace(const std::string& newId, TimePoint now)
{
    const auto& file = m_trust.now().file();
    const bool used = file && (file->find(newId) || std::ranges::find(file->revoked, newId) != file->revoked.end());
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
