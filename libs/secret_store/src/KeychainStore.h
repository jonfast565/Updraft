// +--------------------------------------------------------------------------------------------------+
// | File:        KeychainStore.h                                                                     |
// | Description: On a Mac, keeps secrets in the Keychain.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Release.h"
#include "updraft/secret_store/SecretStore.h"

#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <type_traits>

namespace updraft::secret_store
{

class KeychainStore final : public SecretStore
{
    template <typename Ref>
    using Owned = std::unique_ptr<std::remove_pointer_t<Ref>, Release>;
    using Dictionary = Owned<CFMutableDictionaryRef>;

    static Owned<CFStringRef> text(const std::string& s)
    {
        return Owned<CFStringRef>(CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8*>(s.data()),
                                                          CFIndex(s.size()), kCFStringEncodingUTF8, false));
    }

public:
    Answer read(const std::string& name) override;

    bool keep(const std::string& name, const std::string& secret, const std::string& title) override;

    bool remove(const std::string& name) override
    {
        const OSStatus status = SecItemDelete(query(name).get());

        return status == errSecSuccess || status == errSecItemNotFound;
    }

    bool persistent() const override { return true; }

    std::string describe() const override { return "the macOS Keychain"; }

private:
    static Dictionary query(const std::string& name);
    static Owned<SecAccessRef> ours(CFStringRef label); // which programs may read an entry without a question
};

} // namespace updraft::secret_store
