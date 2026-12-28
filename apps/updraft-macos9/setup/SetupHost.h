// +--------------------------------------------------------------------------------------------------+
// | File:        SetupHost.h                                                                         |
// | Description: The installer's side of the Mac: files and what a package changes, no network and   |
// |              no screen for others.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Mac9Computer.h"
#include "Mac9Files.h"

#include <functional>
#include <string>

namespace updraft::macos9
{

// The installer's side of the Mac: files and what a package changes, no network and no screen for others.
class SetupHost : public Mac9Files
{
public:
    std::function<void(const std::string&, int)> shows; // what goes on, and how much of 100 is done, -1 = not known

    std::string platform() const override { return UPDRAFT_PLATFORM; }

    std::string machineName() const override { return {}; }

    legacy::Computer* computer() override { return &m_computer; }

    std::string refusal(const InstallerSpec&, const std::string&) const override { return "An installer runs none"; }

    legacy::RunResult run(const legacy::RunRequest&) override
    {
        return { legacy::RunResult::End::NotStarted, -1, "An installer runs none" };
    }

    void working(const std::string& what) override
    {
        m_what = what.empty() ? m_what : what;
        show(-1);
    }

    void progress(int percent) override { show(percent); }

private:
    void show(int percent) const
    {
        if (shows)
        {
            shows(m_what, percent);
        }
    }

    Mac9Computer m_computer;
    std::string m_what;
};

} // namespace updraft::macos9
