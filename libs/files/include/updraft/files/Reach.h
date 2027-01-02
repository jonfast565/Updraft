// +--------------------------------------------------------------------------------------------------+
// | File:        Reach.h                                                                             |
// | Description: What may be touched at all: the folders the machine's owner named, or everything,   |
// |              and never what Updraft itself stands on (its keys, its settings, its records).      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Disk.h"
#include "updraft/files/Export.h"
#include "updraft/files/Operation.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::files
{

// What may be touched at all: the folders the machine's owner named, or everything, and never what Updraft itself
// stands on (its keys, its settings, its records). Every way to files asks it, for each folder it enters.
class UPDRAFT_FILES_EXPORT Reach
{
public:
    enum class Use
    {
        Look,
        Enter,  // see what is in it, or put something there
        Write,  // make or replace something there
        Uproot, // take away or rename the thing itself
    };

    // `folders`: none = all. `never`: files and folders, with all that is in them.
    Reach(const Disk& disk, std::vector<std::string> folders, std::vector<std::string> never);

    // What one operation may touch: `within` alone, where it says that; else what `all` opens.
    static std::shared_ptr<const Reach> of(const Operation& op, const Disk& disk, const std::vector<std::string>& never,
                                           std::shared_ptr<const Reach> all);

    // "" or why not: path, own, not-listed, link, system-folder, volume
    std::string refusal(const std::string& path, Use use) const;
    bool isOwn(const Entry& e) const; // one of those that are never touched, whatever its name is

    std::vector<Entry> roots() const; // where looking around begins

private:
    bool listed(const std::string& path, const std::vector<Entry::Id>& way) const;
    bool leadsOut(const std::string& path, bool enters) const;
    bool own(const std::string& path, const std::vector<Entry::Id>& way) const;
    bool aboveOwn(const std::string& path) const;
    std::string stands(const std::string& path) const;

    const Disk& m_disk;
    std::vector<std::string> m_folders;
    std::vector<std::string> m_never;
    std::vector<Entry::Id> m_folderIds;
    std::vector<Entry::Id> m_neverIds;
};

} // namespace updraft::files
