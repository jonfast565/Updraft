// +--------------------------------------------------------------------------------------------------+
// | File:        HelperSetup.h                                                                       |
// | Description: install, status and uninstall.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/boot_helper/Export.h"
#include "updraft/boot_helper/HelperConfig.h"
#include "updraft/boot_helper/HelperPlaces.h"
#include "updraft/boot_net/DnsmasqProgram.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::boot_helper
{

// install, status and uninstall. An install shows what will run and for whom, asks, and copies everything that root
// will run or read into a folder of root's; a later change to one of the originals changes nothing. When a step fails,
// nothing of it is left, and a helper that was there before runs again.
class UPDRAFT_BOOT_HELPER_EXPORT HelperSetup
{
public:
    struct Request
    {
        base::Json network; // BootNetwork's keys, without "ipxe"
        std::string user;   // the account whose agent is let in
                            // files; "" = none
        std::string iPxeBios;
        std::string iPxeEfi;
        std::string iPxeArm64;
        std::string dnsmasq; // the one to copy; "" = looked for
    };

    // The computer, or a test's idea of one.
    struct UPDRAFT_BOOT_HELPER_EXPORT System
    {
        HelperPlaces places = HelperPlaces::ofSystem();
        boot_net::DnsmasqProgram programs = {};
        std::string self;            // the running program
        bool launchd = true;         // else systemd
        bool agentIsSystems = false; // the machine-wide agent is there too, and may use the copy of dnsmasq
        std::function<bool(const std::vector<std::string>& command)> run; // true: it ended well
        std::function<std::optional<std::int64_t>(const std::string& user)> uidOf;
        // A file read with that account's rights: what root alone may read must not end up on the network.
        std::function<std::optional<std::string>(std::int64_t uid, const std::string& path, std::string* why)> readAs;
        std::function<bool(const std::string& question)> ask;
        std::function<void(const std::string& line)> say;
        std::function<bool(const std::string& interfaceName, const std::string& address)> carries;

        static System real();
    };

    explicit HelperSetup(System system)
        : m_s(std::move(system))
    {}

    bool install(const Request& request, std::string* why);
    bool uninstall(std::string* why);
    bool status(); // whether it is installed and runs

    static std::string launchdPlist(const HelperPlaces& p);
    static std::string systemdUnit(const HelperPlaces& p);

private:
    static constexpr const char* kLabel = "com.updraft.boot-helper";
    static constexpr const char* kUnit = "updraft-boot-helper.service";

    struct File
    {
        std::string path;
        std::string name;
        std::string bytes;
    };

    // Everything an install will write, read once: what is shown is what is kept.
    struct Plan
    {
        HelperConfig config;
        std::string program;
        std::vector<File> files;
        std::optional<boot_net::DnsmasqProgram::Candidate> dnsmasq; // to copy; none: `runs` is safe as it is
        std::string runs;
    };

    static bool fail(std::string* why, const std::string& msg);
    static std::string sum(const std::string& bytes);
    static std::string nameOf(const std::string& path);

    bool gather(const Request& r, Plan* out, std::string* why) const;
    bool gatherFiles(const Request& r, std::int64_t uid, Plan* out, std::string* why) const;
    bool gatherDnsmasq(const Request& r, Plan* out, std::string* why) const;
    void show(const Plan& p) const;
    bool write(const Plan& p, std::string* why) const;
    bool put(const std::string& path, const std::string& bytes, bool program, std::string* why) const;
    bool startService(std::string* why) const;
    bool runs() const;
    void stopService() const;
    bool removeAll(bool dnsmasqToo) const;

    std::string before() const { return m_s.places.folder + ".before"; } // an earlier install, while a new one is made

    bool setAside(std::string* why) const;
    std::string takeBack(const std::string& service, bool hadCopy) const; // what became of it, in words

    System m_s;
};

} // namespace updraft::boot_helper
