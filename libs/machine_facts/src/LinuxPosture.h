// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxPosture.h                                                                      |
// | Description: Linux, below a root folder.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/machine_facts/PostureCollector.h"
#include "updraft/machine_facts/PostureParser.h"

#include <chrono>
#include <filesystem>

namespace updraft::agent
{

namespace fs = std::filesystem;

// Linux, below a root folder.
class LinuxPosture
{
    using Outcome = base::Process::Outcome;

public:
    static constexpr std::size_t kToolOutput = 1024 * 1024;

    static base::TimePoint fromUnix(std::int64_t seconds) { return base::TimePoint(std::chrono::seconds(seconds)); }

private:
    static constexpr auto kFreshLists =
        std::chrono::hours(24 * 7); // older package lists would say "nothing to update" wrongly

public:
    LinuxPosture(const std::string& root, const PostureCollector::Exec& exec)
        : m_root(root),
          m_exec(exec)
    {}

    PostureFact diskEncryption() const;

    PostureFact secureBoot() const;

    // ufw or firewalld running is a firewall. Neither running is not "off": the rules may be nftables' own.
    PostureFact firewall() const;

    PostureFact rebootPending() const;

    // From the package lists the machine has already fetched; neither tool goes online with these arguments.
    PostureFact updatesPending() const;

    std::optional<base::TimePoint> bootedAt() const
    {
        const auto stat = base::Fs::readFile(m_root + "/proc/stat", 4 * kToolOutput);
        const auto bootSeconds = stat ? PostureParser::bootSeconds(*stat) : std::nullopt;

        return bootSeconds ? std::optional(fromUnix(*bootSeconds)) : std::nullopt;
    }

private:
    bool exists(const std::string& path) const { return base::Fs::existsAny(m_root + path); }

    // The first of these programs that is installed.
    PostureFact tool(const std::vector<std::string>& programs, const std::vector<std::string>& args,
                     const std::function<PostureFact(const Outcome&)>& parse) const;

    bool active(const std::string& unit) const;

    // The older iptables' filter table is loaded, or whether it is cannot be read.
    bool legacyFilter() const
    {
        const std::string names = "/proc/net/ip_tables_names";
        const auto text = exists(names) ? base::Fs::readFile(m_root + names, 4096) : std::optional<std::string>("");

        return !text || base::Text::contains(*text, "filter");
    }

    bool fresh(const std::vector<std::string>& paths) const;

    // Whether apt has any package list: with none (cleaned away, never fetched) it finds nothing to update. The files
    // keep the server's dates, so when they were fetched shows only on the folder.
    bool aptLists() const;

    bool freshDnf() const;

    const std::string& m_root;
    const PostureCollector::Exec& m_exec;
};

} // namespace updraft::agent
