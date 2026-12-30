// +--------------------------------------------------------------------------------------------------+
// | File:        Vault.h                                                                             |
// | Description: Many secrets behind one entry of the system's store, for a system that asks its     |
// |              user about each entry: the entry holds a key, and the secrets are files sealed with |
// |              it, each bound to its name.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/secret_store/Export.h"
#include "updraft/secret_store/SecretStore.h"

#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace updraft::secret_store
{

// Many secrets behind one entry of the system's store, for a system that asks its user about each entry: the entry
// holds a key, and the secrets are files sealed with it, each bound to its name. So there is one question, for all of
// them.
class UPDRAFT_SECRET_STORE_EXPORT Vault : public SecretStore
{
public:
    static constexpr const char* kEntry = "vault key";

    Vault(std::unique_ptr<SecretStore> entries, std::string folder)
        : m_entries(std::move(entries)),
          m_folder(std::move(folder))
    {}

    ~Vault() override;
    Answer read(const std::string& name) override; // asks nothing when there is no such secret
    bool keep(const std::string& name, const std::string& secret, const std::string& label) override;
    bool remove(const std::string& name) override;
    void askAgain() override;

    bool persistent() const override { return m_entries->persistent(); }

    std::string describe() const override { return m_entries->describe(); }

private:
    bool unlock(bool make); // make: a key when there is none yet
    std::string fileOf(const std::string& name) const;
    std::optional<std::string> open(const std::string& name) const;
    bool seal(const std::string& name, const std::string& secret);
    Answer moveIn(const std::string& name);
    std::unique_ptr<SecretStore> m_entries;
    std::string m_folder;
    std::string m_key;
    bool m_refused = false; // no is an answer, until askAgain()
    std::mutex m_mutex;     // held while the system asks: whoever comes second waits for the same answer
};

} // namespace updraft::secret_store
