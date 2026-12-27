#pragma once
#include "updraft/base/Result.h"
#include "updraft/package/Export.h"

#include <cstdint>
#include <string>

// Binary deltas between two packages (".udelta"): the new package compressed with zstd using the old one as a
// reference prefix (long-distance matching), preceded by a small header that pins both ends by SHA-256, so a delta
// is never applied to the wrong base and its output is always checked against the hash the signed manifest lists.
//
//   "UDLT" 0x01 | base sha256 (32) | target sha256 (32) | target size (u64 LE) | window log (u8) | zstd frame
namespace updraft::pkg
{

struct UPDRAFT_PACKAGE_EXPORT DeltaInfo
{
    std::string baseSha256; // lower-case hex
    std::string targetSha256;
    std::int64_t targetSize = 0;
    int windowLog = 0;
};

class UPDRAFT_PACKAGE_EXPORT Delta
{
public:
    static base::Result<DeltaInfo> make(const std::string& basePath, const std::string& targetPath,
                                        const std::string& outPath, int level = 19);
    static base::Result<DeltaInfo> readInfo(const std::string& deltaPath);
    // Rebuilds the target from base + delta into `outPath` (via outPath + ".part"; only renamed into place when the
    // result matches the header's size and SHA-256). Fails with HashMismatch when `basePath` is not the delta's base.
    static base::Result<DeltaInfo> apply(const std::string& basePath, const std::string& deltaPath,
                                         const std::string& outPath);
};

} // namespace updraft::pkg
