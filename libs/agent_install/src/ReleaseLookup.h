// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseLookup.h                                                                     |
// | Description: Finds the release of a job at the update source, with its signed manifest and the   |
// |              artifact for this machine.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/InstallCourse.h"
#include "updraft/agent_install/InstallHost.h"
#include "updraft/agent_install/JobTeller.h"
#include "updraft/agent_install/ReleaseCheck.h"
#include "updraft/base/Result.h"
#include "updraft/github/Release.h"

#include <functional>
#include <string>

namespace updraft::agent
{

// Finds the release of a job at the update source, with its signed manifest and the artifact for this machine. The
// signature is checked over the raw bytes, before they are read.
class ReleaseLookup
{
public:
    // `done`: the job has release, manifest and artifact.
    ReleaseLookup(InstallHost& host, InstallCourse& course, JobTeller& teller, const ReleaseCheck& check,
                  std::function<void(InstallJob&)> done);

    void start(InstallJob& j);

private:
    void onRelease(InstallJob& j, base::Result<Release> rel);
    void acceptManifest(InstallJob& job, const std::string& bytes, const std::string& sig);

    InstallHost& m_host;
    InstallCourse& m_course;
    JobTeller& m_teller;
    const ReleaseCheck& m_check;
    std::function<void(InstallJob&)> m_done;
};

} // namespace updraft::agent
