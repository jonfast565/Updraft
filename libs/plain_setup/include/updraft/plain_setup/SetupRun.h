// +--------------------------------------------------------------------------------------------------+
// | File:        SetupRun.h                                                                          |
// | Description: Installs, replaces and removes a product.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/plain_setup/Export.h"
#include "updraft/plain_setup/FolderSwap.h"
#include "updraft/plain_setup/SetupGround.h"
#include "updraft/plain_setup/SetupPayload.h"

#include <functional>
#include <optional>
#include <string>

namespace updraft::plain_setup
{

// Installs, replaces and removes a product. After a failure everything is as it was.
class UPDRAFT_PLAIN_SETUP_EXPORT SetupRun
{
public:
    enum class End
    {
        Done = 0,
        Failed = 1,
        Cancelled = 2,
        Restart = 3010 // done, and the computer has to start again: old files are in use
    };

    using Progress = std::function<bool(int percent)>; // false = stop

    SetupRun(SetupDisk& disk, SetupGround& ground, Progress progress)
        : m_disk(disk),
          m_ground(ground),
          m_progress(std::move(progress))
    {}

    // The version in a folder; nullopt when there is none.
    std::optional<SetupList> present(const std::string& folder) const;

    // "" or why this can't go there: not enough space, a newer version, a path that is too long.
    std::string refusal(const SetupList& list, const std::string& folder) const;

    End install(const SetupPayload& payload, SetupSource& source, const std::string& folder);
    End remove(const std::string& folder);

    const std::string& why() const { return m_why; } // after a failure

private:
    std::string write(FolderSwap* swap, const SetupPayload& payload, SetupSource& source);
    std::string writeOwn(FolderSwap* swap, const SetupPayload& payload, SetupSource& source);
    std::string exchange(FolderSwap* swap, const std::optional<SetupList>& before, const SetupList* after);
    std::string tell(const std::optional<SetupList>& before, const SetupList& after, const std::string& folder);
    void removeFolders(const SetupList& before, const SetupList* after, const std::string& folder);
    End failed(FolderSwap* swap, const std::string& why);
    static std::vector<std::string> foldersOf(const SetupList& list); // the deepest first

    SetupDisk& m_disk;
    SetupGround& m_ground;
    Progress m_progress;
    std::string m_why;
};

} // namespace updraft::plain_setup
