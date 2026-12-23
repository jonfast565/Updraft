#include "updraft/keys/SigningKey.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Text.h"

#include <cstdlib>

namespace updraft::keys {

using base::Crypto;

namespace {
std::string fromEnvironment()
{
    const char *env = std::getenv("UPDRAFT_SIGNING_KEY");
    return env ? env : "";
}
}

// The public half is the second half of the secret key; a pair that does not belong together signs nothing that verifies.
std::string SigningKey::publicKeyOf(std::string_view key)
{
    if (key.size() != Crypto::kSecretKeyBytes) return {};
    std::string pub(key.substr(Crypto::kSecretKeyBytes - Crypto::kPublicKeyBytes));
    return Crypto::verify("updraft", Crypto::sign("updraft", key), pub) ? pub : std::string();
}

SigningKey SigningKey::parse(std::string_view base64)
{
    auto raw = Crypto::fromBase64(base::Text::trimmed(std::string(base64)), Crypto::kSecretKeyBytes);
    if (!raw) return {{}, "That isn't a base64 Ed25519 secret key (64 bytes)."};
    return {std::move(*raw), {}};
}

SigningKey SigningKey::load(const KeyRef &which)
{
    if (which.isSaved()) {
        auto l = KeyRing::shared().signingKey(which.role());
        return {std::move(l.key), std::move(l.error)};
    }
    if (which.none()) {
        const std::string env = fromEnvironment();
        return env.empty() ? SigningKey{{}, "Choose a signing key file (or set UPDRAFT_SIGNING_KEY)."} : parse(env);
    }
    auto bytes = base::Fs::readFile(which.path(), 4096);
    if (!bytes) return {{}, "Can't read the key file."};
    SigningKey k = parse(*bytes);
    base::Secret::wipe(*bytes);
    return k;
}

bool SigningKey::available(const std::string &file)
{
    return !file.empty() || !fromEnvironment().empty() || !KeyRing::shared().all().empty();
}

SigningKey SigningKey::find(const std::string &file, Role role)
{
    if (!file.empty()) return load(KeyRef::file(file));
    if (!fromEnvironment().empty()) return load({});
    std::string damaged;
    KeyRing::shared().all(&damaged);
    if (!damaged.empty()) return {{}, damaged};
    if (!KeyRing::shared().signer(role)) return {{}, "Choose a signing key: --key FILE, UPDRAFT_SIGNING_KEY, or save one with: updraftctl key import FILE"};
    SigningKey k = load(KeyRef::saved(role));
    if (!k.ok()) k.error += " Or give it with --key FILE.";
    return k;
}

std::vector<std::string> SigningKey::opening(const std::string &file, std::string *why)
{
    if (file.empty() && fromEnvironment().empty() && !KeyRing::shared().all(why).empty()) return KeyRing::shared().openingKeys(why);
    SigningKey k = find(file, Role::Commands);
    if (!k.ok()) { *why = k.error; return {}; }
    return {std::move(k.key)};
}

} // namespace updraft::keys
