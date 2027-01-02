// +--------------------------------------------------------------------------------------------------+
// | File:        Mac9Host.h                                                                          |
// | Description: Mac OS 9 on PowerPC: applications in StuffIt archives, installers published as      |
// |              MacBinary, and AppleScripts published as text.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "InternetSettings.h"
#include "Mac9Computer.h"
#include "Mac9Disks.h"
#include "Mac9Files.h"
#include "Mac9Screen.h"
#include "MacRestarter.h"
#include "MacSystem.h"
#include "Tls.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/RunRequest.h"
#include "updraft/legacy/RunResult.h"
#include "updraft/legacy/Step.h"
#include "updraft/stuffit/Stream.h"

#include <functional>
#include <memory>
#include <string>

namespace updraft::macos9
{

// Mac OS 9 on PowerPC: applications in StuffIt archives, installers published as MacBinary, and AppleScripts published
// as text.
class Mac9Host : public Mac9Files
{
public:
    std::string platform() const override { return UPDRAFT_PLATFORM; }

    legacy::Computer* computer() override { return &m_computer; }

    legacy::DiskCalls* disks() override { return &m_disks; }

    Mac9Screen* screen() override { return &m_screen; }

    std::string program() const override { return programPath(); }

    std::string machineName() const override;
    ComputerDetails details() const override;
    std::vector<Volume> volumes() const override;

    bool tellsPeople() const override { return true; }

    bool listsPrograms() const override { return !MacSystem::before7(); } // the window does (MacPrograms)

    bool canTell() override { return true; }

    legacy::Restarter* restarter() override { return &m_restarter; }

    Heard tell(const Notice& notice) override { return m_screen.tell(notice); }

    std::string systemVersion() const override;
    std::string systemName() const override;
    std::unique_ptr<legacy::Stream> connect(const std::string& server, int port, std::string* why) override;

    std::unique_ptr<legacy::Datagrams> datagrams() override;
    std::string refusal(const InstallerSpec& spec, const std::string& extension) const override;
    legacy::RunResult run(const legacy::RunRequest& request) override;
    // An AppleScript says how it ended; an application never does.
    legacy::RunResult runInstalled(const legacy::RunRequest& request) override;

    bool tellsHowItEnded(const std::string& file) const override
    {
        return legacy::Paths::extension(file) == ".applescript";
    }

    // Mac OS 9 has no https and no random numbers: both are this client's own. What a person does with mouse and keys,
    // and when, helps.
    bool securesItself() const override { return true; }

    std::unique_ptr<legacy::Stream> secured(std::unique_ptr<legacy::Stream> plain, const std::string& server,
                                            std::string* why) override;
    void happened(const void* event, std::size_t size);

    legacy::ProxySettings proxies() const override { return InternetSettings::proxies(); }

    // An archive's application takes the place of the one before. MacBinary installers never say how they ended.
    bool replaces(const std::string& extension) const override { return extension == ".sit"; }

    void step(const legacy::Step& step) override
    {
        if (onStep)
        {
            onStep(step);
        }
    }

    void progress(int percent) override
    {
        if (onProgress)
        {
            onProgress(percent);
        }
    }

    void working(const std::string& what) override
    {
        if (onWorking)
        {
            onWorking(what);
        }
    }

    std::function<void(const std::string&)> onWorking; // the window shows it; "" = still the same
    std::function<void(int)> onProgress;
    std::function<void(const legacy::Step&)> onStep;

private:
    static std::uint64_t microseconds();
    static void gather(legacy::RandomPool& random);

    legacy::Tls m_tls{ *this, programFolder() };
    Mac9Computer m_computer;
    Mac9Disks m_disks{ m_computer };
    Mac9Screen m_screen;
    MacRestarter m_restarter;
};

} // namespace updraft::macos9
