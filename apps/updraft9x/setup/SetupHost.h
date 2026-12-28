// +--------------------------------------------------------------------------------------------------+
// | File:        SetupHost.h                                                                         |
// | Description: The installer's side of Windows.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NtSystem.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/RunRequest.h"
#include "updraft/legacy/RunResult.h"
#include "Win.h"
#include "WinComputer.h"

#include <functional>
#include <string>

namespace updraft::win9x
{

// The installer's side of Windows. The client's own (Win9xHost) is made for one of the two clients, and has a network,
// a screen and its own folder, none of which an installer needs or has.
class SetupHost : public legacy::Host
{
public:
    std::function<void(const std::string&, int)> shows; // what goes on, and how much of 100 is done, -1 = not known

    legacy::Paths paths() const override { return legacy::Paths(legacy::Paths::Style::Windows); }

    std::string platform() const override { return NtSystem::version() > 0 ? "windowsnt-x86" : "windows9x-x86"; }

    std::string machineName() const override { return {}; }

    std::int64_t uptimeSeconds() const override { return GetTickCount() / 1000; }

    bool makeFolder(const std::string& path) override { return Win::makeFolder(path); }

    legacy::Computer* computer() override { return &m_computer; }

    legacy::Charset::Name charset() const override { return legacy::Charset::Name::Windows1252; }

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

protected:
    bool commit(std::FILE* file) override;

private:
    void show(int percent) const
    {
        if (shows)
        {
            shows(m_what, percent);
        }
    }

    WinComputer m_computer;
    std::string m_what;
};

} // namespace updraft::win9x
