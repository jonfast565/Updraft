#pragma once
#include "updraft/package/Export.h"

#include <cstdint>
#include <string>
#include <string_view>

// Signed packages, for installers run by hand (the agent instead pins the hash from a signed manifest).
// The signature is a detached Ed25519 signature over a small statement, not over the package (which may be gigabytes):
//   statement = {"sha256":"<hex>","size":N,"type":"updraft-package"}   (compact JSON, exact bytes signed)
//   FILE.upkg.sig = {"signature":"<base64>","statement":"<statement>"}
// The "type" field keeps a manifest or policy signature (same key) from passing as a package signature.
namespace updraft::pkg {

class UPDRAFT_PACKAGE_EXPORT PackageSignature {
public:
    // The .sig file contents; empty when the key is not a secret key.
    static std::string sign(std::string_view sha256Hex, std::int64_t size, std::string_view secretKey);
    // "" when `sigFile` is a valid signature by `publicKeyBase64` for a package with this hash and size, else why not.
    static std::string verify(std::string_view sigFile, std::string_view sha256Hex, std::int64_t size, std::string_view publicKeyBase64);
};

} // namespace updraft::pkg
