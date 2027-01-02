// +--------------------------------------------------------------------------------------------------+
// | File:        RiscHost.h                                                                          |
// | Description: RISC OS 5 for the engine: Updraft packages, its own https, and a window that goes   |
// |              on being drawn meanwhile.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RiscComputer.h"
#include "RiscDisks.h"
#include "RiscFile.h"
#include "RiscRestarter.h"
#include "RiscSystem.h"
#include "Tls.h"
#include "updraft/legacy/Host.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::riscos
{

// RISC OS 5 for the engine: Updraft packages, its own https, and a window that goes on being drawn meanwhile.
class RiscHost : public legacy::Host
{
public:
    static const std::string& programFolder(); // "SDFS::RISCOSpi.$.Apps.!Updraft"
    static constexpr const char* kProgram = "!RunImage";

    legacy::Paths paths() const override { return legacy::Paths(legacy::Paths::Style::RiscOs); }

    legacy::Charset::Name charset() const override { return legacy::Charset::Name::RiscOsLatin1; }

    std::string platform() const override { return UPDRAFT_PLATFORM; }

    legacy::Computer* computer() override { return &m_computer; }

    legacy::DiskCalls* disks() override { return &m_disks; }

    std::string program() const override { return programFolder() + "." + kProgram; }

    std::string machineName() const override;

    std::string systemVersion() const override { return RiscSystem::name(); }

    std::vector<Volume> volumes() const override;

    bool listsPrograms() const override { return true; }

    std::int64_t uptimeMilliseconds() const override { return std::int64_t(RiscSystem::ticks()) * 10; }

    bool makeFolder(const std::string& path) override { return RiscFile::makeFolder(path); }

    std::unique_ptr<legacy::Stream> open(const std::string& path, bool write) override;

    bool remove(const std::string& path) override
    {
        return RiscFile::kind(path) == RiscFile::Kind::File && RiscFile::remove(path);
    }

    bool rename(const std::string& from, const std::string& to) override { return RiscFile::rename(from, to); }

    std::vector<Listed> list(const std::string& folder) override;
    std::string realPath(const std::string& folder) const override;
    std::unique_ptr<legacy::Stream> connect(const std::string& server, int port, std::string* why) override;

    std::unique_ptr<legacy::Datagrams> datagrams() override;

    bool securesItself() const override { return true; }

    std::unique_ptr<legacy::Stream> secured(std::unique_ptr<legacy::Stream> plain, const std::string& server,
                                            std::string* why) override;

    std::string refusal(const InstallerSpec& spec, const std::string& extension) const override;
    legacy::RunResult run(const legacy::RunRequest& request) override;
    legacy::RunResult runInstalled(const legacy::RunRequest& request) override;

    // Only this client: it says so by its return code, and draws nothing. Any other application goes on for as long as
    // it likes, and never says how it ended.
    bool tellsHowItEnded(const std::string& file) const override;

    bool tellsPeople() const override { return true; }

    bool canTell() override { return bool(onTell); }

    Heard tell(const Notice& notice) override { return onTell ? onTell(notice) : Heard::Nobody; }

    legacy::Restarter* restarter() override { return &m_restarter; }

    void working(const std::string& what) override;
    void step(const legacy::Step& step) override;
    void progress(int percent) override;

    void happened(const void* event, std::size_t size); // what a person does, and when, is hard to guess

    std::function<void(const std::string&)> onWorking; // "" = still the same
    std::function<void(int)> onProgress;
    std::function<void(const legacy::Step&)> onStep;
    std::function<Heard(const Notice&)> onTell;
    std::function<bool()> onPause; // the desktop's turn; false = give up

protected:
    bool commit(std::FILE* file) override;

private:
    static void gather(legacy::RandomPool& random);

    legacy::Tls m_tls{ *this, programFolder() };
    RiscComputer m_computer;
    RiscDisks m_disks;
    RiscRestarter m_restarter;
};

} // namespace updraft::riscos
