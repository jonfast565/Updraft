// +--------------------------------------------------------------------------------------------------+
// | File:        FolderSwap.h                                                                        |
// | Description: Puts new files into a folder in the place of old ones, or nothing at all.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/plain_setup/Export.h"
#include "updraft/plain_setup/SetupDisk.h"

#include <string>
#include <utility>
#include <vector>

namespace updraft::plain_setup
{

// Puts new files into a folder in the place of old ones, or nothing at all. New ones are written beside them first,
// old ones are kept until everything is in place.
class UPDRAFT_PLAIN_SETUP_EXPORT FolderSwap
{
public:
    FolderSwap(SetupDisk& disk, std::string folder);

    std::string open(); // also brings back what an attempt that was cut off had taken away. "" or why not

    std::string fresh(const std::string& path, std::string* at); // where to write a new file: "" or why not
    std::string take(const std::string& path);                   // away with the old one, if there is one
    std::string put(const std::string& path);                    // the new one in its place
    std::string makeFolder(const std::string& path);

    void undo();
    bool commit(); // false when old files are in use until the computer starts again

private:
    std::string work(const std::string& path) const;
    std::string recover();
    std::string bringBack(const std::string& path); // in the folder with the old ones
    static std::string parentOf(const std::string& path);

    SetupDisk& m_disk;
    std::string m_folder;
    std::vector<std::string> m_made;                          // folders
    std::vector<std::pair<std::string, std::string>> m_moves; // from, to
};

} // namespace updraft::plain_setup
