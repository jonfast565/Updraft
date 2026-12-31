#include "GitHub.h"

#include "TokenFile.h"
#include "updraft/base/CommandLine.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/publish/Destination.h"
#include "updraft/publish/PolicyPublisher.h"

#include <cstdlib>
#include <iostream>

using namespace updraft;

bool GitHub::parse(base::CommandLine& p, const std::vector<std::string>& args, int* code)
{
    std::string why;
    if (!p.parse(args, &why))
    {
        std::cerr << "error: " << why << "\n" << p.helpText();

        *code = kUsage;

        return false;
    }

    if (p.helpRequested())
    {
        std::cout << p.helpText();

        *code = kOk;

        return false;
    }

    return true;
}

GitHub::GitHub(const base::CommandLine& p)
    : m_repo(RepoRef::parse(p.value("repo")))
{
    if (p.isSet("api"))
    {
        m_config.apiBase = p.value("api");
    }

    m_config.token = p.isSet("token-file") ? TokenFile::text(p.value("token-file")) : env("GITHUB_TOKEN");

    if (m_config.token.empty())
    {
        m_config.token = keys::KeyRing::shared().githubToken(m_config.apiBase);
    }
}

base::Result<FetchedFile> GitHub::fetch(const std::string& path, const std::string& ref) const
{
    io::EventLoop loop;
    io::CurlHttpClient http(loop);
    GitHubClient gh(m_config, http);
    std::optional<base::Result<FetchedFile>> res;

    const auto callback = [&](base::Result<FetchedFile> r)
    {
        res.emplace(std::move(r));
        loop.stop();
    };

    gh.fetchFile(m_repo, path, ref, {}, callback);

    if (!res)
    {
        loop.run();
    }

    return std::move(*res);
}

publish::PolicyPublisher GitHub::policies(const std::string& path, const std::string& branch) const
{
    publish::Destination destination;
    destination.kind = publish::Destination::Kind::GitHub;
    destination.repo = m_repo.toString();
    destination.branch = branch;
    destination.api = m_config.apiBase;
    destination.path = path;

    return { destination, m_config.token };
}
