#pragma once
#include "updraft/legacy/Host.h"
#include "updraft/legacy/Payload.h"
#include "updraft/legacy/StuffIt.h"

#include <Files.h>
#include <functional>
#include <string>
#include <vector>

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

// Installs what is in a StuffIt archive: the application, or the folder with one, goes into the Applications folder of the
// same disk. What was there before goes into the Trash, where anybody can get it back.
class MacArchive
{
public:
    static legacy::RunResult install(legacy::Host& host, const legacy::RunRequest& request,
                                     const std::function<void()>& tick);

private:
    static constexpr OSType kApplication = 'APPL';
    static std::string unpack(legacy::Host& host, const legacy::RunRequest& request, const MacFolder& to,
                              const std::function<void()>& tick);
    static std::string applications(const std::string& wanted, const MacFolder& area, MacFolder* out);
    static std::vector<legacy::Payload::Item> list(const MacFolder& folder);
    static std::string place(const std::string& name, const MacFolder& from, const MacFolder& to);
    static bool toTrash(const FSSpec& item, FSSpec* there);
    static bool move(const FSSpec& item, const MacFolder& to);
    static bool sameApplication(const MacFolder& a, const MacFolder& b, const std::string& name);
    static OSType creatorOf(const MacFolder& folder, const std::string& name); // 0: not an application
    static bool holdsApplication(const MacFolder& folder);
};

} // namespace updraft::macos9
