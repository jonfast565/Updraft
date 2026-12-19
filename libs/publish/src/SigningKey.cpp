#include "updraft/publish/SigningKey.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <cstdlib>

namespace updraft::publish {

SigningKey SigningKey::load(const std::string &file)
{
    std::string text;
    const char *env = std::getenv("UPDRAFT_SIGNING_KEY");
    if (!file.empty()) {
        auto bytes = base::Fs::readFile(file, 4096);
        if (!bytes) return {{}, "Can't read the key file."};
        text = std::move(*bytes);
    } else if (env) {
        text = env;
    } else {
        return {{}, "Choose a signing key file (or set UPDRAFT_SIGNING_KEY)."};
    }
    auto raw = base::Crypto::fromBase64(base::Text::trimmed(text), 64);
    if (!raw) return {{}, "That isn't a base64 Ed25519 secret key (64 bytes)."};
    return {std::move(*raw), {}};
}

} // namespace updraft::publish
