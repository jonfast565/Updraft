// +--------------------------------------------------------------------------------------------------+
// | File:        MacFile.h                                                                           |
// | Description: Files through the File Manager.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Host.h"
#include "updraft/stuffit/Stream.h"

#include <Files.h>
#include <memory>
#include <string>
#include <vector>

namespace updraft::macos9
{

// Files through the File Manager. The compiler's C library opens everything for writing, which a CD refuses, and can
// neither rename nor delete.
class MacFile
{
public:
    enum class Fork
    {
        Data,
        Resource
    };
    static constexpr OSType kCreator = 'UpDr';

    static OSErr spec(const std::string& path, FSSpec* out); // fnfErr when only the last name is missing
    static std::unique_ptr<legacy::Stream> open(const FSSpec& spec, Fork fork, bool write);
    static bool isFolder(const std::string& path);
    static bool makeFolder(const std::string& path);
    static bool remove(const std::string& path);
    static bool rename(const std::string& from, const std::string& to);
    static bool carry(const std::string& from,
                      const std::string& to);         // to another folder of the same disk, also while it is open
    static std::int64_t dataSize(const FSSpec& spec); // -1 when it is not a file
    static std::vector<legacy::Host::Listed> list(const std::string& folder);
    static std::string pathOf(FSSpec spec); // "Macintosh HD:Folder:Name"

    static void pstring(const std::string& s, Str255 out); // cut at 255

    static std::string text(ConstStr255Param s) { return std::string(reinterpret_cast<const char*>(s) + 1, s[0]); }

private:
    static bool folderId(const std::string& path, long* id);
};

} // namespace updraft::macos9
