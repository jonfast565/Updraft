// +--------------------------------------------------------------------------------------------------+
// | File:        DnsmasqProgram.h                                                                    |
// | Description: Which dnsmasq to run.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/boot_net/Export.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::boot_net
{

// Which dnsmasq to run. Root starts none that other people can change. Homebrew's belongs to a person, so on a Mac root
// runs a copy of it in a folder of the system's, made once with that person's yes. The copy is never renewed by itself:
// whoever can change Homebrew's file would then choose what root runs. A newer one is only reported.
class UPDRAFT_BOOT_NET_EXPORT DnsmasqProgram
{
public:
    struct UPDRAFT_BOOT_NET_EXPORT Places
    {
        std::vector<std::string> system = { "/usr/sbin/dnsmasq", "/sbin/dnsmasq" };
        std::string folder = "/Library/Application Support/Updraft dnsmasq"; // of the copy
        std::vector<std::string> others = { "/usr/local/sbin/dnsmasq", "/opt/homebrew/sbin/dnsmasq" };
        std::function<bool(const std::string&)>
            safe;         // whether only administrators can change it; empty: TrustedPath's word
        bool root = true; // whether it will run as root
        bool changeable(const std::string& path) const; // others can change it
    };

    // A program read for copying: what a person says yes to is what is written.
    struct UPDRAFT_BOOT_NET_EXPORT Candidate
    {
        std::string path;
        std::string sha256;
        std::string bytes;
        std::string described() const; // the file behind any link (its folder names the version), its size and hash
    };
    enum class Copy
    {
        None,
        Fresh,
        Older,
        SourceGone
    }; // Older: the program it was made from has changed since

    explicit DnsmasqProgram(Places places)
        : m_places(std::move(places))
    {}

    DnsmasqProgram();

    // The one to run: `named` by the owner, the system's, the copy, or another that is safe. "" when there is none.
    std::string find(const std::string& named) const;
    // What to tell the owner about the one find() gives; "" when all is well.
    std::string warning(const std::string& named) const;
    Copy copy() const;

    std::string copyPath() const { return m_places.folder + "/dnsmasq"; }

    // A program to copy: `from`, or the first of the other places. nullopt with a reason when there is none that may be
    // copied.
    std::optional<Candidate> candidate(const std::string& from, std::string* why) const;
    bool keep(const Candidate& c, std::string* why) const;
    bool forget() const; // removes the copy

private:
    static bool runsAsRoot();
    static DnsmasqProgram::Places here();

    std::string recordPath() const { return m_places.folder + "/source.json"; }

    Places m_places;
};

} // namespace updraft::boot_net
