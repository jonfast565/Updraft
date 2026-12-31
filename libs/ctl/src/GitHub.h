// +--------------------------------------------------------------------------------------------------+
// | File:        GitHub.h                                                                            |
// | Description: The GitHub options: what the reader and the publisher need.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/github/FetchedFile.h"
#include "updraft/github/GitHubConfig.h"
#include "updraft/github/RepoRef.h"
#include "updraft/publish/GitHubPublisher.h"
#include "updraft/publish/PolicyPublisher.h"

#include <cstdlib>

using namespace updraft;

// The GitHub options: what the reader and the publisher need.
class GitHub
{
public:
    static constexpr int kOk = 0;
    static constexpr int kUsage = 2;
    // Parses, prints the help when asked; false when the command should stop (*code says how).
    static bool parse(base::CommandLine& p, const std::vector<std::string>& args, int* code);

private:
    static std::string env(const char* name)
    {
        const char* v = std::getenv(name);

        return v ? v : "";
    }

public:
    explicit GitHub(const base::CommandLine& p);

    const RepoRef& repo() const { return m_repo; }

    bool hasToken() const { return !m_config.token.empty(); }

    // One file of the repository, read on a local loop with the curl backend.
    base::Result<FetchedFile> fetch(const std::string& path, const std::string& ref) const;

    publish::GitHubPublisher publisher() const
    {
        publish::GitHubPublisher::Config config;
        config.apiBase = m_config.apiBase;
        config.token = m_config.token;
        config.userAgent = m_config.userAgent;

        return publish::GitHubPublisher(std::move(config));
    }

    publish::PolicyPublisher policies(const std::string& path, const std::string& branch) const;

    publish::GitHubPublisher::Repo target() const { return { m_repo.owner, m_repo.repo }; }

private:
    GitHubConfig m_config;
    RepoRef m_repo;
};
