// +--------------------------------------------------------------------------------------------------+
// | File:        PackageSignature.h                                                                  |
// | Description: Makes and checks the .sig file of a package that is installed by hand, over its     |
// |              hash and size.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/CarriedProof.h"
#include "updraft/package/Export.h"

#include <cstdint>
#include <string>
#include <string_view>

// Signed packages, for installers run by hand (the agent instead pins the hash from a signed manifest). FILE.upkg.sig
// is a CarriedProof of kind `package` over a small statement, not over the package, which may be gigabytes:
// {"sha256":"<hex>","size":N}
namespace updraft::pkg
{

class UPDRAFT_PACKAGE_EXPORT PackageSignature
{
public:
    // The .sig file contents; empty when the key is not a secret key. `files`: the trust file that lists the signer.
    static std::string sign(std::string_view sha256Hex, std::int64_t size, std::string_view secretKey,
                            const CarriedProof::Files& files);
    // "" when an account of that root's fleet that may publish releases signed a package with this hash and size, else
    // why not.
    static std::string verify(std::string_view sigFile, std::string_view sha256Hex, std::int64_t size,
                              std::string_view rootKey);
};

} // namespace updraft::pkg
