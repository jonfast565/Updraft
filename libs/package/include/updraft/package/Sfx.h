#pragma once
#include "updraft/package/Export.h"
#include "updraft/base/Result.h"

#include <cstdint>
#include <string>
#include <string_view>

// Self-extracting installer = <stub executable> <.upkg bytes> <u64 little-endian package size> "UDSFX001", or, with an
// embedded package signature (PackageSignature.h), <stub> <.upkg> <.sig> <u64 package size> <u64 sig size> "UDSFX002".
// Executables ignore data appended after their image, so the stub runs unchanged (code-signing a stub must
// happen after appending, or the signature will not cover the payload). A signed Windows installer carries its
// certificate table after our trailer; Sfx::find() follows the PE header to find the trailer anyway.
namespace updraft::pkg {

struct UPDRAFT_PACKAGE_EXPORT EmbeddedPackage {
    std::int64_t offset = 0;
    std::int64_t size = 0;
    std::int64_t sigOffset = 0;   // sigSize 0 = no embedded signature (UDSFX001)
    std::int64_t sigSize = 0;
};

class UPDRAFT_PACKAGE_EXPORT Sfx {
public:
    static base::Result<bool> write(const std::string &stubPath, const std::string &packagePath, const std::string &outPath,
                                    std::string_view signature = {});
    static base::Result<std::string> readSignature(const std::string &exePath);   // empty: none
    // An Error of kind NotFound when the file carries no package.
    static base::Result<EmbeddedPackage> find(const std::string &exePath);
    static base::Result<bool> copyPackage(const std::string &exePath, const std::string &destPath);
};

} // namespace updraft::pkg
