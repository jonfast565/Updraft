// +--------------------------------------------------------------------------------------------------+
// | File:        LegacyDigest.h                                                                      |
// | Description: MD5 and SHA-1, only because file formats demand them (dpkg's md5sums, rpm's header  |
// |              digests).                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace updraft::base
{

// MD5 and SHA-1, only because file formats demand them (dpkg's md5sums, rpm's header digests). They prove nothing
// about who made a file: signatures and the manifest's SHA-256 do that.
class UPDRAFT_BASE_EXPORT LegacyDigest
{
public:
    static std::string md5(std::string_view data);  // raw 16 bytes
    static std::string sha1(std::string_view data); // raw 20 bytes

private:
    static std::uint32_t rotl(std::uint32_t x, int n);
    static std::string padded(std::string_view data, bool bigEndianLength);
    static std::uint32_t word(const std::string& m, std::size_t at, bool bigEndian);
    static void put(std::string& out, std::uint32_t v, bool bigEndian);
};

} // namespace updraft::base
