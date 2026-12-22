// The Windows Credential Manager: a generic credential per name, for this user on this machine. Written, not verified.
#include "updraft/secret_store/SecretStore.h"

#include "updraft/base/Text.h"

#include <windows.h>

#include <wincred.h>

namespace updraft::secret_store {

namespace {
class CredentialStore final : public SecretStore {
public:
    std::optional<std::string> get(const std::string &name) override
    {
        PCREDENTIALW c = nullptr;
        if (!CredReadW(target(name).c_str(), CRED_TYPE_GENERIC, 0, &c)) return std::nullopt;
        std::string out(reinterpret_cast<const char *>(c->CredentialBlob), c->CredentialBlobSize);
        CredFree(c);
        return out;
    }
    bool set(const std::string &name, const std::string &secret) override
    {
        if (secret.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE) return false;
        std::wstring t = target(name), user = L"session";
        std::string blob = secret;
        CREDENTIALW c{};
        c.Type = CRED_TYPE_GENERIC;
        c.TargetName = t.data();
        c.UserName = user.data();
        c.CredentialBlob = reinterpret_cast<LPBYTE>(blob.data());
        c.CredentialBlobSize = DWORD(blob.size());
        c.Persist = CRED_PERSIST_LOCAL_MACHINE;   // not roamed
        return CredWriteW(&c, 0) != 0;
    }
    void remove(const std::string &name) override { CredDeleteW(target(name).c_str(), CRED_TYPE_GENERIC, 0); }
    bool persistent() const override { return true; }
    std::string describe() const override { return "the Windows Credential Manager"; }

private:
    static std::wstring target(const std::string &name)
    {
        const std::u16string u = base::Text::toUtf16("Updraft Fleet: " + name);
        return std::wstring(u.begin(), u.end());
    }
};
} // namespace

std::unique_ptr<SecretStore> SecretStore::native() { return std::make_unique<CredentialStore>(); }

} // namespace updraft::secret_store
