// +--------------------------------------------------------------------------------------------------+
// | File:        SecretStore.h                                                                       |
// | Description: Short secrets by name, kept by the system: the macOS Keychain, the Windows          |
// |              Credential Manager, the Secret Service on Linux (GNOME Keyring, KWallet).           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/secret_store/Export.h"

#include <memory>
#include <optional>
#include <string>

namespace updraft::secret_store
{

// Short secrets by name, kept by the system: the macOS Keychain, the Windows Credential Manager, the Secret Service on
// Linux (GNOME Keyring, KWallet). Never a settings file. Calls may show the system's own prompt.
class UPDRAFT_SECRET_STORE_EXPORT SecretStore
{
public:
    virtual ~SecretStore() = default;

    // `refused`: there may be one, but the system or its owner would not hand it out (locked, "Deny", no screen to ask
    // on).
    struct Answer
    {
        std::optional<std::string> secret;
        bool refused = false;
    };

    virtual Answer read(const std::string& name) = 0;
    virtual bool keep(const std::string& name, const std::string& secret,
                      const std::string& label) = 0; // label: what the system's own window calls it

    std::optional<std::string> get(const std::string& name) { return read(name).secret; }

    bool set(const std::string& name, const std::string& secret) { return keep(name, secret, "Updraft Fleet session"); }

    virtual bool remove(const std::string& name) = 0; // false: it may still be there

    virtual void askAgain() {} // after a refusal, when a person tries once more

    virtual bool persistent() const = 0;      // false: gone when the program ends
    virtual std::string describe() const = 0; // "the macOS Keychain"

    // The system's store, the same one for the whole program: it asks its user only once. One in memory when there is
    // none, or when UPDRAFT_SECRET_STORE=memory asks for that.
    static std::shared_ptr<SecretStore> system();

private:
    static std::unique_ptr<SecretStore> native(); // per platform; null when there is none
};

} // namespace updraft::secret_store
