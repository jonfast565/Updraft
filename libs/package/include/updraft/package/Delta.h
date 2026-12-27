// +--------------------------------------------------------------------------------------------------+
// | File:        Delta.h                                                                             |
// | Description: Makes and applies binary deltas between two packages, pinned to both by SHA-256.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Result.h"
#include "updraft/package/DeltaInfo.h"
#include "updraft/package/Export.h"

#include <cstdint>
#include <fstream>
#include <optional>
#include <string>

struct ZSTD_CCtx_s;

namespace updraft::pkg
{

// Binary deltas between two packages (".udelta"): the new package compressed with zstd using the old one as a
// reference prefix (long-distance matching), preceded by a small header that pins both ends by SHA-256, so a delta
// is never applied to the wrong base and its output is always checked against the hash the signed manifest lists.
//
//   "UDLT" 0x01 | base sha256 (32) | target sha256 (32) | target size (u64 LE) | window log (u8) | zstd frame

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

private:
    static int windowLogFor(std::int64_t baseSize, std::int64_t targetSize);
    static std::string headerBytes(const std::string& baseSha, const std::string& targetSha, std::int64_t targetSize,
                                   int windowLog);
    static std::uint64_t readLe64(const char* p);
    static base::Result<DeltaInfo> parseHeader(const std::string& h);
    static std::string readHeader(std::ifstream& f);
    // The header and the compressed target; nothing is left behind when that fails.
    static std::optional<base::Error> write(ZSTD_CCtx_s* cctx, const std::string& header, std::ifstream& target,
                                            const std::string& outPath);
};

} // namespace updraft::pkg
