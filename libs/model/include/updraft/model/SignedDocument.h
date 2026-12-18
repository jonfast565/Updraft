#pragma once
#include "updraft/model/Export.h"

#include <string>
#include <string_view>

namespace updraft {

// A detached Ed25519 signature over the *raw bytes* of a document, checked before the document is parsed.
class UPDRAFT_MODEL_EXPORT SignedDocument {
public:
    // `signatureFile` is the base64 text of the .sig file, `publicKeyBase64` the trusted publisher key.
    // Empty on success, else a human-readable reason.
    static std::string verify(std::string_view document, std::string_view signatureFile, std::string_view publicKeyBase64);
    // Publisher side: the .sig file contents for raw document bytes (empty when the key is not a secret key).
    static std::string sign(std::string_view document, std::string_view secretKey);
};

} // namespace updraft
