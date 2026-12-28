// The macOS Keychain: a generic password per name in the user's default keychain, for this device only.
#include "KeychainStore.h"

#include "updraft/secret_store/SecretStore.h"

#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

namespace updraft::secret_store
{

KeychainStore::Answer KeychainStore::read(const std::string& name)
{
    const auto answer = query(name);

    CFDictionarySetValue(answer.get(), kSecReturnData, kCFBooleanTrue);
    CFDictionarySetValue(answer.get(), kSecMatchLimit, kSecMatchLimitOne);

    CFTypeRef found = nullptr;

    const OSStatus status = SecItemCopyMatching(answer.get(), &found);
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

    const auto answer = query(name);

    const OSStatus updated = SecItemUpdate(answer.get(), change.get());
    if (updated != errSecItemNotFound)
    {
        return updated == errSecSuccess;
    }

    CFDictionarySetValue(answer.get(), kSecValueData, data.get());

    const auto label = text(title);

    CFDictionarySetValue(answer.get(), kSecAttrLabel, label.get());
    return SecItemAdd(answer.get(), nullptr) == errSecSuccess;
}

KeychainStore::Dictionary KeychainStore::query(const std::string& name)
{
    Dictionary dictionary(
        CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    const auto service = text("Updraft Fleet");
    const auto account = text(name);

    CFDictionarySetValue(dictionary.get(), kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(dictionary.get(), kSecAttrService, service.get());
    CFDictionarySetValue(dictionary.get(), kSecAttrAccount, account.get());
    CFDictionarySetValue(dictionary.get(), kSecAttrSynchronizable, kCFBooleanFalse); // never to other devices
    return dictionary;
}

std::unique_ptr<SecretStore> SecretStore::native()
{
    return std::make_unique<KeychainStore>();
}

} // namespace updraft::secret_store
