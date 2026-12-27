#include "updraft/secret_store/SecretStore.h"

#include "updraft/base/Process.h"
#include "updraft/base/Secret.h"

namespace updraft::secret_store
{

std::unique_ptr<SecretStore> SecretStore::system()
{
    if (base::Environment::system().value("UPDRAFT_SECRET_STORE") != "memory")
    {
        if (auto s = native())
        {
            return s;
        }
    }

    return std::make_unique<MemoryStore>();
}

#if !defined(__APPLE__) && !defined(_WIN32) && !defined(__linux__)
std::unique_ptr<SecretStore> SecretStore::native()
{
    return nullptr;
}
#endif

MemoryStore::~MemoryStore()
{
    for (auto& [name, secret] : m_secrets)
    {
        base::Secret::wipe(secret);
    }
}

SecretStore::Answer MemoryStore::read(const std::string& name)
{
    const auto it = m_secrets.find(name);
    return it == m_secrets.end() ? Answer{} : Answer{ it->second };
}

bool MemoryStore::keep(const std::string& name, const std::string& secret, const std::string&)
{
    m_secrets[name] = secret;
    return true;
}

bool MemoryStore::remove(const std::string& name)
{
    const auto it = m_secrets.find(name);

    if (it == m_secrets.end())
    {
        return true;
    }

    base::Secret::wipe(it->second);
    m_secrets.erase(it);
    return true;
}

} // namespace updraft::secret_store
