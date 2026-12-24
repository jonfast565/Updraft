#pragma once
#include "updraft/base/Result.h"
#include "updraft/model/KeyChain.h"
#include "updraft/publish/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::publish {

// Signs the next step of a key chain (model/KeyChain.h). Secret keys are the raw 64 bytes; nothing of them is kept.
class UPDRAFT_PUBLISH_EXPORT KeySteps {
public:
    // `next` becomes valid beside the key of `signer`.
    static base::Result<KeyChain> add(KeyChain chain, std::string_view signer, std::string_view next);
    // `key` (public) stops counting, except for the release manifests with these SHA-256 hashes.
    static base::Result<KeyChain> retire(KeyChain chain, std::string_view signer, std::string_view key, const std::vector<std::string> &manifests);

private:
    static base::Result<KeyChain> sign(KeyChain chain, std::string payload, const std::vector<std::string_view> &secrets);
};

} // namespace updraft::publish
