// The macOS Keychain: a generic password in the user's default keychain, for this device only. macOS asks the user
// about each entry and each program apart, so there is one entry (Vault), and all of Updraft's programs may read it.
#include "KeychainStore.h"

#include "updraft/base/AppPaths.h"
#include "updraft/base/Fs.h"
#include "updraft/secret_store/SecretStore.h"
#include "updraft/secret_store/Vault.h"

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

    const auto access = ours(label.get());
    if (access)
    {
        CFDictionarySetValue(answer.get(), kSecAttrAccess, access.get());
    }

    return SecItemAdd(answer.get(), nullptr) == errSecSuccess;
}

// The file keychain's access lists are deprecated, and the only ones for programs without a provisioning profile.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

KeychainStore::Owned<SecAccessRef> KeychainStore::ours(CFStringRef label)
{
    const Owned<CFMutableArrayRef> programs(CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks));

    const auto trust = [&](const char* path)
    {
        SecTrustedApplicationRef program = nullptr;
        if (SecTrustedApplicationCreateFromPath(path, &program) == errSecSuccess)
        {
            CFArrayAppendValue(programs.get(), program);
            CFRelease(program);
        }
    };

    trust(nullptr); // this one

    for (const char* path :
         {
             "/Applications/Updraft Fleet.app", "/Applications/Updraft Fleet.app/Contents/MacOS/updraftctl",
             "/Applications/Updraft Packager.app"
         })
    {
        if (base::Fs::existsAny(path))
        {
            trust(path);
        }
    }

    SecAccessRef access = nullptr;

    SecAccessCreate(label, programs.get(), &access);
    return Owned<SecAccessRef>(access);
}

#pragma clang diagnostic pop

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
    return std::make_unique<Vault>(std::make_unique<KeychainStore>(),
                                   base::AppPaths::userDataHome() + "/updraft-fleet/secrets");
}

} // namespace updraft::secret_store
