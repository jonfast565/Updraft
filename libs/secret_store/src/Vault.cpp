#include "updraft/secret_store/Vault.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Secret.h"
#include "updraft/base/TrustedPath.h"

namespace updraft::secret_store
{

using base::Crypto;
using base::Fs;
using base::Secret;

namespace
{

constexpr std::size_t kMaxFile = 1024 * 1024;

}

Vault::~Vault()
{
    Secret::wipe(m_key);
}

void Vault::askAgain()
{
    const std::lock_guard lock(m_mutex);

    m_refused = false;
}

bool Vault::unlock(bool make)
{
    if (!m_key.empty() || m_refused)
    {
        return !m_key.empty();
    }

    Answer kept = m_entries->read(kEntry);

    if (!kept.secret && !kept.refused && make)
    {
        std::string fresh = Crypto::toBase64(Crypto::randomBytes(Secret::kKeyBytes));

        if (m_entries->keep(kEntry, fresh, "Updraft keys and sign-ins"))
        {
            kept = m_entries->read(kEntry); // what is there counts, should another program have been first
        }

        Secret::wipe(fresh);
    }

    m_refused = kept.refused;

    if (kept.secret)
    {
        m_key = Crypto::fromBase64(*kept.secret, Secret::kKeyBytes).value_or(std::string());
        Secret::wipe(*kept.secret);
    }

    return !m_key.empty();
}

std::string Vault::fileOf(const std::string& name) const
{
    return m_folder + "/" + Crypto::sha256Hex(name);
}

std::optional<std::string> Vault::open(const std::string& name) const
{
    const auto sealed = Fs::readFile(fileOf(name), kMaxFile);

    return sealed ? Secret::open(*sealed, m_key, name) : std::nullopt;
}

bool Vault::seal(const std::string& name, const std::string& secret)
{
    return base::TrustedPath::makePrivateDir(m_folder, 0700, nullptr) &&
           Fs::writeFileAtomic(fileOf(name), Secret::seal(secret, m_key, name), Fs::Access::Private, nullptr);
}

SecretStore::Answer Vault::read(const std::string& name)
{
    const std::lock_guard lock(m_mutex);

    if (!Fs::existsAny(fileOf(name)))
    {
        return moveIn(name);
    }

    if (!unlock(false))
    {
        return { std::nullopt, m_refused };
    }

    return { open(name), false };
}

// A key that still has an entry of its own comes in here when it is first needed; the entry goes once the key can be
// read here. A sign-in is only dropped: signing in again is less trouble than one more question of the system.
SecretStore::Answer Vault::moveIn(const std::string& name)
{
    if (name.starts_with("session ") || name.starts_with("device "))
    {
        m_entries->remove(name);
        return {};
    }

    const Answer own = m_entries->read(name);

    if (own.secret && unlock(true) && seal(name, *own.secret) && open(name) == own.secret)
    {
        m_entries->remove(name);
    }

    return own;
}

bool Vault::keep(const std::string& name, const std::string& secret, const std::string&)
{
    const std::lock_guard lock(m_mutex);

    return unlock(true) && seal(name, secret);
}

bool Vault::remove(const std::string& name)
{
    const std::lock_guard lock(m_mutex);
    const std::string file = fileOf(name);

    return m_entries->remove(name) && (!Fs::existsAny(file) || Fs::remove(file));
}

} // namespace updraft::secret_store
