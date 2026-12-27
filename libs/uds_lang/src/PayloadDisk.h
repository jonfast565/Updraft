// +--------------------------------------------------------------------------------------------------+
// | File:        PayloadDisk.h                                                                       |
// | Description: File names with the rules Qt's file engine had: names read from the disk are valid  |
// |              UTF-8 with a leading byte order mark dropped, and NFC on macOS; names given to the  |
// |              disk are NFD on macOS.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace updraft::uds
{

// File names with the rules Qt's file engine had: names read from the disk are valid UTF-8 with a leading byte order
// mark dropped, and NFC on macOS; names given to the disk are NFD on macOS. A name holding NUL is never on the disk.
class PayloadDisk
{
public:
    static std::string fromDisk(const std::filesystem::path& p);
    static std::optional<std::filesystem::path> toDisk(const std::string& name);
    static std::string canonical(const std::string& path); // "" when it does not exist
    static bool isFile(const std::string& path);           // a regular file, through links
    static bool isDir(const std::string& path);            // through links
    static bool isSymLink(const std::string& path);
    static bool ownerCanExecute(const std::string& path);
    static std::vector<std::string> list(const std::string& dir); // names of every entry but "." and ".."
    // Every entry below `dir` (not into linked folders), as `dir` + "/" + relative path.
    static void walk(const std::string& dir, std::vector<std::string>* out, int depth = 0);
};

} // namespace updraft::uds
