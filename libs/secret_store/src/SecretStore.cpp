#include "updraft/secret_store/SecretStore.h"

#include "updraft/base/Environment.h"
#include "updraft/secret_store/MemoryStore.h"

namespace updraft::secret_store
{

std::shared_ptr<SecretStore> SecretStore::system()
{
    if (base::Environment::system().value("UPDRAFT_SECRET_STORE") != "memory")
    {
        static const std::shared_ptr<SecretStore> shared = native();
        if (shared)
        {
            return shared;
        }
    }

    return std::make_shared<MemoryStore>();
}

#if !defined(__APPLE__) && !defined(_WIN32) && !defined(__linux__)
std::unique_ptr<SecretStore> SecretStore::native()
{
    return nullptr;
}

#endif

} // namespace updraft::secret_store
