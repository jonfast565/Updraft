// +--------------------------------------------------------------------------------------------------+
// | File:        MemoryStore.h                                                                       |
// | Description: Kept in this process only: for systems without a store, and for tests.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/secret_store/Export.h"
#include "updraft/secret_store/SecretStore.h"

#include <map>
#include <string>

namespace updraft::secret_store
{

// Kept in this process only: for systems without a store, and for tests.
class UPDRAFT_SECRET_STORE_EXPORT MemoryStore : public SecretStore
{
public:
    ~MemoryStore() override;
    Answer read(const std::string& name) override;
    bool keep(const std::string& name, const std::string& secret, const std::string& label) override;
    bool remove(const std::string& name) override;

    bool persistent() const override { return false; }

    std::string describe() const override { return "memory only (it is forgotten when the program ends)"; }

private:
    std::map<std::string, std::string> m_secrets;
};

} // namespace updraft::secret_store
