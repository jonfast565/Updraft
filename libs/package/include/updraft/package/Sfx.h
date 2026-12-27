// +--------------------------------------------------------------------------------------------------+
// | File:        Sfx.h                                                                               |
// | Description: Self-extracting installers: a package appended to a stub program, written and found |
// |              again.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Result.h"
#include "updraft/package/EmbeddedPackage.h"
#include "updraft/package/Export.h"

#include <cstddef>
#include <fstream>
#include <string>
#include <string_view>

namespace updraft::pkg
{

// Self-extracting installer = <stub executable> <.upkg bytes> <u64 little-endian package size> "UDSFX001", or, with an
// embedded package signature (PackageSignature.h), <stub> <.upkg> <.sig> <u64 package size> <u64 sig size> "UDSFX002".
// Executables ignore data appended after their image, so the stub runs unchanged (code-signing a stub must
// happen after appending, or the signature will not cover the payload). A signed Windows installer carries its
// certificate table after our trailer; Sfx::find() follows the PE header to find the trailer anyway.

class UPDRAFT_PACKAGE_EXPORT Sfx
{
public:
    static base::Result<bool> write(const std::string& stubPath, const std::string& packagePath,
                                    const std::string& outPath, std::string_view signature = {});
    static base::Result<std::string> readSignature(const std::string& exePath); // empty: none
    // An Error of kind NotFound when the file carries no package.
    static base::Result<EmbeddedPackage> find(const std::string& exePath);
    static base::Result<bool> copyPackage(const std::string& exePath, const std::string& destPath);

private:
    static std::uint64_t le(const char* p, int bytes);
    static std::string le64(std::uint64_t v);
    static std::optional<std::string> readAt(std::ifstream& f, std::int64_t at, std::size_t n);
    static bool copyBytes(std::ifstream& in, std::int64_t count, std::ofstream& out);
    static std::int64_t certificateTableOffset(std::ifstream& f, std::int64_t fileSize);
    static base::Result<EmbeddedPackage> parseTrailer(std::ifstream& f, std::int64_t end, int maxPad);
    // The two kinds of trailer, each ending at `end`.
    static base::Result<EmbeddedPackage> withoutSignature(std::ifstream& f, std::int64_t end);
    static base::Result<EmbeddedPackage> withSignature(std::ifstream& f, std::int64_t end);
    static base::Error corrupt();
};

} // namespace updraft::pkg
