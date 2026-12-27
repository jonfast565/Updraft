// The macOS Keychain: a generic password per name in the user's default keychain, for this device only.
#include "KeychainStore.h"

#include "updraft/secret_store/SecretStore.h"

#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

namespace updraft::secret_store
{

KeychainStore::Answer KeychainStore::read(const std::string& name)
{
    const auto q = query(name);
    CFDictionarySetValue(q.get(), kSecReturnData, kCFBooleanTrue);
    CFDictionarySetValue(q.get(), kSecMatchLimit, kSecMatchLimitOne);
    CFTypeRef found = nullptr;

    const OSStatus status = SecItemCopyMatching(q.get(), &found);
    if (status != errSecSuccess || !found)
    {
        return { std::nullopt, status != errSecItemNotFound };
    }

    const Owned<CFDataRef> data(static_cast<CFDataRef>(found));
    return
    {
        std::string(reinterpret_cast<const char*>(CFDataGetBytePtr(data.get())),
                    std::size_t(CFDataGetLength(data.get())))
    };
}

bool KeychainStore::keep(const std::string& name, const std::string& secret, const std::string& title)
{
    const Owned<CFDataRef> data(
        CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(secret.data()), CFIndex(secret.size())));
    const Dictionary change(
        CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    CFDictionarySetValue(change.get(), kSecValueData, data.get());
    const auto q = query(name);

    const OSStatus updated = SecItemUpdate(q.get(), change.get());
    if (updated != errSecItemNotFound)
    {
        return updated == errSecSuccess;
    }

    CFDictionarySetValue(q.get(), kSecValueData, data.get());
    const auto label = text(title);
    CFDictionarySetValue(q.get(), kSecAttrLabel, label.get());
    return SecItemAdd(q.get(), nullptr) == errSecSuccess;
}

KeychainStore::Dictionary KeychainStore::query(const std::string& name)
{
    Dictionary q(
        CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    const auto service = text("Updraft Fleet");
    const auto account = text(name);
    CFDictionarySetValue(q.get(), kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(q.get(), kSecAttrService, service.get());
    CFDictionarySetValue(q.get(), kSecAttrAccount, account.get());
    CFDictionarySetValue(q.get(), kSecAttrSynchronizable, kCFBooleanFalse); // never to other devices
    return q;
}

std::unique_ptr<SecretStore> SecretStore::native()
{
    return std::make_unique<KeychainStore>();
}

} // namespace updraft::secret_store
