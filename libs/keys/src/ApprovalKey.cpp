#include "updraft/keys/ApprovalKey.h"

#include "updraft/keys/KeyRef.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Text.h"
#include "updraft/keys/KeyRing.h"

#include <cstdlib>

namespace updraft::keys
{

using base::Crypto;

std::string ApprovalKey::fromEnvironment()
{
    const char* env = std::getenv("UPDRAFT_APPROVAL_KEY");

    return env ? env : "";
}

// The public half is the second half of the secret key; a pair that does not belong together approves nothing that
// verifies.
std::string ApprovalKey::publicKeyOf(std::string_view key)
{
    if (key.size() != Crypto::kSecretKeyBytes)
    {
        return {};
    }

    std::string pub(key.substr(Crypto::kSecretKeyBytes - Crypto::kPublicKeyBytes));

    return Crypto::verify("updraft", Crypto::sign("updraft", key), pub) ? pub : std::string();
}

ApprovalKey ApprovalKey::parse(std::string_view base64)
{
    auto raw = Crypto::fromBase64(base::Text::trimmed(std::string(base64)), Crypto::kSecretKeyBytes);

    if (!raw)
    {
        return { {}, "That isn't a base64 Ed25519 secret key (64 bytes)." };
    }

    return { std::move(*raw), {} };
}

ApprovalKey ApprovalKey::load(const KeyRef& which)
{
    if (which.isSaved())
    {
        auto approvalKey = KeyRing::shared().approvalKey();

        return { std::move(approvalKey.key), std::move(approvalKey.error) };
    }

    if (which.none())
    {
        const std::string env = fromEnvironment();

        return env.empty() ? ApprovalKey{ {}, "Choose an approval key file (or set UPDRAFT_APPROVAL_KEY)." }
                           : parse(env);
    }

    auto bytes = base::Fs::readFile(which.path(), 4096);

    if (!bytes)
    {
        return { {}, "Can't read the key file." };
    }

    ApprovalKey key = parse(*bytes);

    base::Secret::wipe(*bytes);
    return key;
}

bool ApprovalKey::available(const std::string& file)
{
    return !file.empty() || !fromEnvironment().empty() || !KeyRing::shared().all().empty();
}

ApprovalKey ApprovalKey::find(const std::string& file)
{
    if (!file.empty())
    {
        return load(KeyRef::file(file));
    }

    if (!fromEnvironment().empty())
    {
        return load({});
    }

    std::string damaged;

    KeyRing::shared().all(&damaged);

    if (!damaged.empty())
    {
        return { {}, damaged };
    }

    if (!KeyRing::shared().approver())
    {
        return
        {
            {},
            "Choose an approval key: --key FILE, UPDRAFT_APPROVAL_KEY, or save one with: updraftctl key import FILE"
        };
    }

    ApprovalKey key = load(KeyRef::saved());

    if (!key.ok())
    {
        key.error += " Or give it with --key FILE.";
    }

    return key;
}

std::vector<std::string> ApprovalKey::opening(const std::string& file, std::string* why)
{
    if (file.empty() && fromEnvironment().empty() && !KeyRing::shared().all(why).empty())
    {
        return KeyRing::shared().openingKeys(why);
    }

    ApprovalKey key = find(file);

    if (!key.ok())
    {
        *why = key.error;

        return {};
    }

    return { std::move(key.key) };
}

} // namespace updraft::keys
