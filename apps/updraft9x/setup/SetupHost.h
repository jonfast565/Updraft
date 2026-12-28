// +--------------------------------------------------------------------------------------------------+
// | File:        SetupHost.h                                                                         |
// | Description: The installer's side of Windows.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NtSystem.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/RunRequest.h"
#include "updraft/legacy/RunResult.h"
#include "updraft/legacy/SetupWork.h"
#include "Win.h"
#include "WinComputer.h"

#include <string>

namespace updraft::win9x
{

// The installer's side of Windows. The client's own (Win9xHost) is made for one of the two clients, and has a network,
// a screen and its own folder, none of which an installer needs or has.
class SetupHost : public legacy::Host
{
public:
    legacy::SetupWork* setupWork() override { return &m_work; }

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

    void working(const std::string& what) override { m_work.working(what); }

    void progress(int percent) override { m_work.progress(percent); }

protected:
    bool commit(std::FILE* file) override;

private:
    WinComputer m_computer;
    legacy::SetupWork m_work;
};

} // namespace updraft::win9x
