#pragma once
#include "NtFeatures.h"

#include <string>
#include <windows.h>

namespace updraft::win9x {

class NtSystem {
public:
    static int version();                     // 0 = Windows 95 to Me, else 4 (NT), 5 (2000, XP), 6 (Vista, 7)
    static std::string wrongProgram();        // "" = this is the client for this Windows, else which one is
    static std::string systemFile(const char *name);   // in the system folder; "" = not there
    static const char *lockName();            // one client at a time on the computer, not only in one person's session
    // Files have owners there, and an administrator runs what the settings say: "" when nobody else can change this file or
    // folder, else why not. Also "" for anyone but an administrator, and on a disk without permissions.
    static std::string distrust(const std::string &path);

    static bool administrator();

private:
    static bool trusted(void *sid);
};

// All that an installer starts, so a time limit ends all of it.
class NtJob {
public:
    NtJob();
    ~NtJob();
    NtJob(const NtJob &) = delete;
    NtJob &operator=(const NtJob &) = delete;
    explicit operator bool() const { return m_job != nullptr; }
    bool add(HANDLE process) const;           // before it runs
    void end() const;

private:
    HANDLE m_job = nullptr;
};

} // namespace updraft::win9x
