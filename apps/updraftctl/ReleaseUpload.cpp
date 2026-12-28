#include "ReleaseUpload.h"

#include "FleetCommand.h"
#include "GitHub.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/github/ReleaseDocuments.h"
#include "updraft/github/StaticLayout.h"
#include "updraft/publish/GitHubPublisher.h"
#include "updraft/publish/ReleaseFolder.h"
#include "updraft/publish/ServerPublisher.h"

#include <cstdlib>
#include <iostream>

using namespace updraft;

std::string ReleaseUpload::manifestName() const
{
    return m_p.isSet("shared") ? ReleaseDocuments::manifestOf(m_built.product) : ReleaseDocuments::kManifest;
}

int ReleaseUpload::toFolder() const
{
    const std::string dir = m_p.value("out-dir");

    std::string why;
    if (!base::Fs::makeDirs(dir, &why) || !write(dir + "/" + manifestName(), m_built.json, &why) ||
        !write(dir + "/" + manifestName() + ReleaseDocuments::kSignature, m_built.signature, &why))
    {
        return fail(why);
    }

    std::cout << "wrote manifest for " << m_built.product << " " << m_built.version << " (" << m_built.assetNames.size()
              << " artifact(s)) to " << dir << "\n";
    return GitHub::kOk;
}

int ReleaseUpload::toServer(const std::string& server, const std::string& key) const
{
    publish::ServerPublisher::Host host;

    host.progress = [last = std::int64_t(-1)](std::int64_t sent, std::int64_t all) mutable
    {
        const std::int64_t tenth = all > 0 ? sent * 10 / all : 10;

        if (tenth != last)
        {
            std::cout << "sent " << tenth * 10 << "% of " << base::Text::bytesIec(double(all)) << "\n" << std::flush;
        }

        last = tenth;
    };

    const auto release =
        publish::ServerPublisher({ server, FleetCommand::tokenFor(server, m_p.value("fleet-token-file")) }, host)
            .release(m_built, m_files, key, m_tag);

    if (!release)
    {
        return fail(release.error().message);
    }

    std::cout << "released " << release->product << " " << release->version << " to " << server << "\n"
              << "next: updraftctl policy promote " << release->product << " " << release->version << " --server "
              << server << " --channel stable ...\n";
    return GitHub::kOk;
}

int ReleaseUpload::toStaticHost(const std::string& key) const
{
    const std::string to = m_p.value("to");

    if (to.starts_with("server:") && to.size() > 7)
    {
        return toServer(to.substr(7), key);
    }

    if (to.rfind("dir:", 0) != 0 || to.size() <= 4)
    {
        return usage("--to expects dir:PATH or server:URL");
    }

    const std::string root = to.substr(4);

    std::string why;
    if (!publish::ReleaseFolder::write(root, m_tag, m_built, m_files, &why))
    {
        return fail(why);
    }

    std::cout << "released " << m_built.product << " " << m_built.version << " to "
              << absolute(root + "/" + StaticLayout::releaseDir(m_built.product, m_tag)) << "\n"
              << "next: updraftctl policy promote " << m_built.product << " " << m_built.version << " --file "
              << absolute(root + "/channels.json") << " --channel stable ...\n"
              << "      then copy " << root
              << " to the server (agents: \"source\": {\"kind\": \"https\", \"url\": ...})\n";
    return GitHub::kOk;
}

int ReleaseUpload::toGitHub(const std::string& notes) const
{
    if (!m_p.isSet("repo"))
    {
        return usage("--repo (or --to dir:PATH, or --out-dir) required");
    }

    const GitHub gh(m_p);

    if (!gh.repo().isValid())
    {
        return usage("--repo must be owner/repo");
    }

    if (!gh.hasToken())
    {
        return usage(
            "a GitHub token with write access is required (set GITHUB_TOKEN, or save one: updraftctl key github)");
    }

    publish::GitHubPublisher pub = gh.publisher();

    const auto step = [](const std::string& what)
    {
        std::cout << what << "…\n" << std::flush;
    };

    const auto rel = pub.publishRelease(gh.target(),
                                        {
                                            m_tag, m_p.value("title"), notes, m_p.isSet("prerelease"), m_files,
                                            m_built.json, m_built.signature, manifestName()
                                        },
                                        step);
    if (!rel)
    {
        return fail(rel.error().message);
    }

    std::cout << "released " << m_built.product << " " << m_built.version << " as " << gh.repo().toString() << "@"
              << m_tag << "\n"
              << "next: updraftctl policy promote " << m_built.product << " " << m_built.version
              << " --channel stable --rollout 10 ...\n";
    return GitHub::kOk;
}
