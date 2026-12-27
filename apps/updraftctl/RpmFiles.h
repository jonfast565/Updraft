// +--------------------------------------------------------------------------------------------------+
// | File:        RpmFiles.h                                                                          |
// | Description: The per-file tags of the main header and the cpio payload, built together.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FileEntry.h"

#include <cstdint>
#include <vector>

namespace updraft::nativepkg
{

// The per-file tags of the main header and the cpio payload, built together.
struct RpmFiles
{
    static std::string cpioEntry(std::uint32_t ino, std::uint32_t mode, const std::string& name,
                                 const std::string& data);

    static std::string hex8(std::uint32_t v);

    std::string payload;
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

    void add(const FileEntry& f, std::uint32_t ino);
};

} // namespace updraft::nativepkg

using namespace updraft;
