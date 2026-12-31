#include "ReleaseLookup.h"

#include "updraft/github/ReleaseDocuments.h"
#include "updraft/model/Manifest.h"

#include <utility>

namespace updraft::agent
{

ReleaseLookup::ReleaseLookup(InstallHost& host, InstallCourse& course, JobTeller& teller, const ReleaseCheck& check,
                             std::function<void(InstallJob&)> done)
    : m_host(host),
      m_course(course),
      m_teller(teller),
      m_check(check),
      m_done(std::move(done))
{}

void ReleaseLookup::start(InstallJob& j)
{
    const ProductConfig* pc = m_host.productConfig(j.spec.product);

    m_teller.progress(j, "resolve", 0, "Looking up release " + j.spec.version);

    const auto onFound = [this, id = j.id](base::Result<Release> rel)
    {
        if (InstallJob* const job = m_course.running(id))
        {
            onRelease(*job, std::move(rel));
        }
    };

    m_host.source().releaseByTag(pc->name, pc->repo, pc->tagPrefix + j.spec.version, onFound);
}

void ReleaseLookup::onRelease(InstallJob& j, base::Result<Release> rel)
{
    if (!rel.ok())
    {
        m_course.fail("resolve", rel.error().message);
        return;
    }

    j.release = *rel;

    const auto [ma, sa] = ReleaseDocuments::of(j.release, j.spec.product);

    if (!ma || !sa)
    {
        m_course.fail("resolve", "release has no approved manifest");
        return;
    }

    auto callback = [this, id = j.id, sa = sa](base::Result<std::string> mb)
    {
        if (!m_course.running(id))
        {
            return;
        }

        if (!mb.ok())
        {
            m_course.fail("resolve", mb.error().message);
            return;
        }

        auto onManifestSignature = [this, id, manifestBytes = *mb](base::Result<std::string> sb)
        {
            if (!m_course.running(id))
            {
                return;
            }

            if (!sb.ok())
            {
                m_course.fail("resolve", sb.error().message);
                return;
            }

            acceptManifest(*m_course.running(id), manifestBytes, *sb);
        };

        m_host.source().fetchAsset(*sa, std::move(onManifestSignature));
    };

    m_host.source().fetchAsset(*ma, std::move(callback));
}

void ReleaseLookup::acceptManifest(InstallJob& job, const std::string& bytes, const std::string& sig)
{
    const std::string bad = m_host.verifyRelease(bytes, sig);

    if (!bad.empty() && !job.trustAsked)
    {
        // whoever signed it may be newer than the file known here
        job.trustAsked = true;

        auto then = [this, id = job.id, bytes, sig]
        {
            if (InstallJob* const job = m_course.running(id))
            {
                acceptManifest(*job, bytes, sig);
            }
        };

        return m_host.fetchTrust(std::move(then));
    }

    job.unvouched = !bad.empty();

    if (job.unvouched)
    {
        m_course.fail("verify", "manifest signature: " + bad);
        return;
    }

    std::string parseError;
    const auto manifest = Manifest::fromJson(bytes, &parseError);

    if (!manifest)
    {
        m_course.fail("verify", "manifest invalid: " + parseError);
        return;
    }

    if (const std::string why = m_check.manifest(job, *manifest); !why.empty())
    {
        m_course.fail("verify", why);
        return;
    }

    const Artifact& artifact =
        *manifest->artifactFor(m_host.platformFor(job.spec.product)); // there is one, or it was refused

    if (artifact.external())
    {
        job.hosts = m_host.servers(job.spec.product, artifact);
    }

    if (artifact.url.empty() && !job.release.asset(artifact.asset))
    {
        m_course.fail("resolve", "release is missing asset " + artifact.asset);
        return;
    }

    job.manifest = *manifest;
    job.artifact = artifact;
    m_done(job);
}

} // namespace updraft::agent
