// +--------------------------------------------------------------------------------------------------+
// | File:        FileStore.h                                                                         |
// | Description: Secrets in one file that only this account can read, for a service: nobody is there |
// |              to unlock the system's store.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/secret_store/SecretStore.h"

#include <map>
#include <mutex>
#include <optional>
#include <string>

namespace updraft::secret_store
{

// Secrets in one file that only this account can read, for a service: nobody is there to unlock the system's store.
class UPDRAFT_SECRET_STORE_EXPORT FileStore : public SecretStore
{
public:
    // The folder is made when it is missing. nullptr (and *why) when others could read or change what is in it.
    static std::unique_ptr<FileStore> open(const std::string& folder, std::string* why);
    Answer read(const std::string& name) override;
    bool keep(const std::string& name, const std::string& secret, const std::string& label) override;
    bool remove(const std::string& name) override;

    bool persistent() const override { return true; }

    std::string describe() const override { return m_file; }

private:
    explicit FileStore(std::string file)
        : m_file(std::move(file))
    {}

    std::optional<std::map<std::string, std::string>> load() const; // nullopt: there, but it can't be read
    bool save(const std::map<std::string, std::string>& all) const;
    std::string m_file;
    std::mutex m_mutex;
};

} // namespace updraft::secret_store
