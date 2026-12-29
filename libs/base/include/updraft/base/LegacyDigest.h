// +--------------------------------------------------------------------------------------------------+
// | File:        LegacyDigest.h                                                                      |
// | Description: MD5 and SHA-1, only because file formats demand them (dpkg's md5sums, rpm's header  |
// |              digests).                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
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
    // MD5 of something that arrives in pieces.
    class UPDRAFT_BASE_EXPORT Md5
    {
    public:
        void add(std::string_view data);
        std::string finish(); // raw 16 bytes; it is spent afterwards

    private:
        std::uint32_t m_state[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };
        std::string m_rest; // less than a block
        std::uint64_t m_size = 0;
    };

    static std::string md5(std::string_view data);  // raw 16 bytes
    static std::string sha1(std::string_view data); // raw 20 bytes

private:
    static std::uint32_t rotl(std::uint32_t x, int n);
    static std::string padded(std::string_view data, bool bigEndianLength,
                              std::uint64_t before = 0); // `before`: bytes that went ahead of it
    static std::uint32_t word(const std::string& m, std::size_t at, bool bigEndian);
    static void addMd5Block(const std::string& text, std::size_t block, std::uint32_t (&state)[4]);
    static std::uint32_t md5Mix(int step, std::uint32_t wordB, std::uint32_t wordC, std::uint32_t wordD);
    static int md5WordIndex(int step); // which word of the block a step adds
    static void addSha1Block(const std::string& text, std::size_t block, std::uint32_t (&state)[5]);
    static std::uint32_t sha1Mix(int step, std::uint32_t wordB, std::uint32_t wordC, std::uint32_t wordD);
    static void put(std::string& out, std::uint32_t v, bool bigEndian);
};

} // namespace updraft::base
