#pragma once
#include "updraft/secret_store/Export.h"

#include <map>
#include <memory>
#include <optional>
#include <string>

namespace updraft::secret_store {

// Short secrets by name, kept by the system: the macOS Keychain, the Windows Credential Manager, the Secret Service on
// Linux (GNOME Keyring, KWallet). Never a settings file. Calls may show the system's own prompt.
class UPDRAFT_SECRET_STORE_EXPORT SecretStore {
public:
    virtual ~SecretStore() = default;
    virtual std::optional<std::string> get(const std::string &name) = 0;
    virtual bool set(const std::string &name, const std::string &secret) = 0;
    virtual void remove(const std::string &name) = 0;
    virtual bool persistent() const = 0;        // false: gone when the program ends
    virtual std::string describe() const = 0;   // "the macOS Keychain"

    // The system's store; one in memory when there is none, or when UPDRAFT_SECRET_STORE=memory asks for that.
    static std::unique_ptr<SecretStore> system();

private:
    static std::unique_ptr<SecretStore> native();   // per platform; null when there is none
};

// Kept in this process only: for systems without a store, and for tests.
class UPDRAFT_SECRET_STORE_EXPORT MemoryStore : public SecretStore {
public:
    ~MemoryStore() override;
    std::optional<std::string> get(const std::string &name) override;
    bool set(const std::string &name, const std::string &secret) override;
    void remove(const std::string &name) override;
    bool persistent() const override { return false; }
    std::string describe() const override { return "memory only (it is forgotten when the program ends)"; }

private:
    std::map<std::string, std::string> m_secrets;
};

} // namespace updraft::secret_store
