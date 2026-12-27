// +--------------------------------------------------------------------------------------------------+
// | File:        NtJob.h                                                                             |
// | Description: All that an installer starts, so a time limit ends all of it.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>

namespace updraft::win9x
{

// All that an installer starts, so a time limit ends all of it.
class NtJob
{
public:
    NtJob();
    ~NtJob();
    NtJob(const NtJob&) = delete;
    NtJob& operator=(const NtJob&) = delete;

    explicit operator bool() const { return m_job != nullptr; }

    bool add(HANDLE process) const; // before it runs
    void end() const;

private:
    HANDLE m_job = nullptr;
};

} // namespace updraft::win9x
