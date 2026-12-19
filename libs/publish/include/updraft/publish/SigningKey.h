#pragma once
#include "updraft/publish/Export.h"

#include <string>

namespace updraft::publish {

// Loads the publisher's Ed25519 secret key (64 bytes, base64) from a file, or from $UPDRAFT_SIGNING_KEY when no file is
// given. Shared by updraftctl and the fleet console so both read the key the same way. On failure `key` is empty and
// `error` says why in one sentence (never the key's content).
class UPDRAFT_PUBLISH_EXPORT SigningKey {
public:
    std::string key;
    std::string error;
    bool ok() const { return !key.empty(); }

    static SigningKey load(const std::string &file);
};

} // namespace updraft::publish
