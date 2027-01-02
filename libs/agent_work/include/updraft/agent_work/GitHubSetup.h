// +--------------------------------------------------------------------------------------------------+
// | File:        GitHubSetup.h                                                                       |
// | Description: Gives this machine the GitHub App its build pools ask for runners with, once it was |
// |              tried with GitHub.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_work/Export.h"
#include "updraft/build_pool/GitHubRunners.h"

#include <functional>
#include <optional>
#include <string>

namespace updraft::agent
{

// Gives this machine the GitHub App its build pools ask for runners with, once it was tried with GitHub.
class UPDRAFT_AGENT_WORK_EXPORT GitHubSetup
{
public:
    struct Options
    {
        std::string organization;
        std::string app;   // the client ID
        std::string key;   // the text of the key file
        std::string group; // "" = Default
    };

    using Log = std::function<void(const std::string& line)>;

    GitHubSetup(Options options, build_pool::GitHubRunners::Send send, std::function<base::TimePoint()> now, Log log)
        : m_opt(std::move(options)),
          m_send(std::move(send)),
          m_now(std::move(now)),
          m_log(std::move(log))
    {}

    // The config file's text in, the new text out; nullopt and why. The new text holds the key.
    std::optional<std::string> run(const std::string& config, std::string* why);

private:
    std::string check() const;

    Options m_opt;
    build_pool::GitHubRunners::Send m_send;
    std::function<base::TimePoint()> m_now;
    Log m_log;
};

} // namespace updraft::agent
