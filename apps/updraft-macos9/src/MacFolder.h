// +--------------------------------------------------------------------------------------------------+
// | File:        MacFolder.h                                                                         |
// | Description: Folders by their number, as the File Manager likes them best: a path may only have  |
// |              255 characters.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdio>
#include <Files.h>
#include <string>
#include <cstddef>
#include <cstdio>

namespace updraft::macos9
{

// Folders by their number, as the File Manager likes them best: a path may only have 255 characters.
struct MacFolder
{
    static constexpr std::size_t kLongestName = 31;
    short volume = 0;
    long id = 0;
    OSErr item(const std::string& name, FSSpec* out) const;     // fnfErr when there is none of that name
    bool enter(const std::string& name, MacFolder* out) const;  // false when it is not a folder in this one
    bool at(short index, FSSpec* out, CInfoPBRec* about) const; // the index-th thing in it, from 1
    std::string path() const;                                   // "Macintosh HD:Folder"; "" when it is gone
    bool empty() const;                                         // deletes all that is in it

    static bool isFolder(const CInfoPBRec& about) { return about.hFileInfo.ioFlAttrib & 0x10; }
};

} // namespace updraft::macos9
