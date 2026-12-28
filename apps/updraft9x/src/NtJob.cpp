#include "NtJob.h"

#include "NtCalls.h"
#include "NtSystem.h"

#include <accctrl.h>
#include <cstdio>

namespace updraft::win9x
{

namespace
{

using MakeJob = HANDLE WINAPI(SECURITY_ATTRIBUTES*, const char*);
using AssignJob = BOOL WINAPI(HANDLE, HANDLE);
using EndJob = BOOL WINAPI(HANDLE, UINT);

}

NtJob::NtJob()
{
    const auto make = UPDRAFT_NT_JOBS && NtSystem::version() >= 5
                          ? NtCalls::find<MakeJob>(NtCalls::kKernel, "CreateJobObjectA")
                          : nullptr;
    if (make)
    {
        m_job = make(nullptr, nullptr);
    }
}

NtJob::~NtJob()
{
    if (m_job)
    {
        CloseHandle(m_job); // what an installer leaves running goes on
    }
}

bool NtJob::add(HANDLE process) const
{
    const auto assign = NtCalls::find<AssignJob>(NtCalls::kKernel, "AssignProcessToJobObject");

    return m_job && assign && assign(m_job, process);
}

void NtJob::end() const
{
    if (const auto stop = NtCalls::find<EndJob>(NtCalls::kKernel, "TerminateJobObject"))
    {
        stop(m_job, 1);
    }
}

} // namespace updraft::win9x
