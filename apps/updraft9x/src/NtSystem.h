#pragma once
#include <string>
#include <windows.h>

// What Windows NT, 2000 and later have and 95 does not. One program runs on all of them, so none of this may be imported: it is
// looked up while the program runs. Built with UPDRAFT_NT_FEATURES=0, the program does everywhere what it does on 95.
#ifndef UPDRAFT_NT_FEATURES
#define UPDRAFT_NT_FEATURES 1
#endif

namespace updraft::win9x {

class NtSystem {
public:
    static int version();                     // 0 = Windows 95 to Me, else 4 (NT), 5 (2000, XP), 6 (Vista, 7)
    static std::string systemFile(const char *name);   // in the system folder; "" = not there
    static const char *lockName();            // one client at a time on the computer, not only in one person's session
    // Files have owners there, and an administrator runs what the settings say: "" when nobody else can change this file or
    // folder, else why not. Also "" for anyone but an administrator, and on a disk without permissions.
    static std::string distrust(const std::string &path);
    // A new file that only administrators, the system and this person can read, for the key of this computer; INVALID_HANDLE_VALUE where that is not possible.
    static HANDLE createPrivate(const std::string &path);

private:
    static bool administrator();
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
