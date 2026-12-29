// +--------------------------------------------------------------------------------------------------+
// | File:        WinGround.h                                                                         |
// | Description: Windows' list of applications, the Start menu and PATH.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RegKey.h"

#include "updraft/plain_setup/SetupGround.h"

namespace updraft::plain_setup
{

// Windows' list of applications, the Start menu and PATH.
class WinGround : public SetupGround
{
public:
    explicit WinGround(const SetupList& list)
        : m_list(list)
    {}

    std::string installed(const std::string& id) const override;
    std::string enter(const SetupList& list, const std::string& folder) override;
    void leave(const SetupList& list, const std::string& folder) override;

private:
    static std::string keyOf(const std::string& id);
    static bool enlist(const SetupList& list, const std::string& folder);
    static bool changePath(const std::string& folder, bool adds);
    static std::string folderOf(const SetupList& list, const std::string& folder); // of what is offered
    static std::string programOf(const SetupList& list, const std::string& folder);

    const SetupList& m_list;
};

} // namespace updraft::plain_setup
