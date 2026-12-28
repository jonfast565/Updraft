// +--------------------------------------------------------------------------------------------------+
// | File:        SetupHost.h                                                                         |
// | Description: The installer's side of the Mac: files and what a package changes, no network and   |
// |              no screen for others.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Mac9Computer.h"
#include "Mac9Files.h"
#include "updraft/legacy/SetupWork.h"

#include <string>

namespace updraft::macos9
{

// The installer's side of the Mac: files and what a package changes, no network and no screen for others.
class SetupHost : public Mac9Files
{
public:
    legacy::SetupWork* setupWork() override { return &m_work; }

    std::string platform() const override { return UPDRAFT_PLATFORM; }

    std::string machineName() const override { return {}; }

    legacy::Computer* computer() override { return &m_computer; }

    std::string refusal(const InstallerSpec&, const std::string&) const override { return "An installer runs none"; }

    legacy::RunResult run(const legacy::RunRequest&) override
    {
        return { legacy::RunResult::End::NotStarted, -1, "An installer runs none" };
    }

    void working(const std::string& what) override { m_work.working(what); }

    void progress(int percent) override { m_work.progress(percent); }

private:
    Mac9Computer m_computer;
    legacy::SetupWork m_work;
};

} // namespace updraft::macos9
