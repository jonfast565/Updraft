// +--------------------------------------------------------------------------------------------------+
// | File:        RpmFiles.h                                                                          |
// | Description: The per-file tags of the main header and the cpio payload, built together.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/PackedFile.h"

#include <cstdint>
#include <vector>

namespace updraft::installers
{

// The per-file tags of the main header and the cpio payload, built together.
struct RpmFiles
{
    // What stands before a file in the archive, padded; its bytes follow, and padding() of them.
    static std::string cpioHead(std::uint32_t ino, std::uint32_t mode, const std::string& name, std::int64_t size);

    static std::string padding(std::int64_t size); // up to the next four bytes

    static std::string hex8(std::uint32_t v);

    std::vector<std::string> dirnames;
    std::vector<std::string> basenames;
    std::vector<std::string> digests;
    std::vector<std::string> linktos;
    std::vector<std::string> langs;
    std::vector<std::string> users;
    std::vector<std::string> groups;
    std::vector<std::uint32_t> sizes;
    std::vector<std::uint32_t> mtimes;
    std::vector<std::uint32_t> flags;
    std::vector<std::uint32_t> dirIdx;
    std::vector<std::uint32_t> inodes;
    std::vector<std::uint32_t> devices;
    std::vector<std::uint32_t> verify;
    std::vector<std::uint16_t> modes;
    std::vector<std::uint16_t> rdevs;
    std::int64_t total = 0;

    static std::uint32_t mode(const PackedFile& file); // with what kind of thing it is

    void add(const PackedFile& file, std::uint32_t ino, const std::string& digest);
};

} // namespace updraft::installers
