#include "FolderLock.h"

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

FolderLock::FolderLock(const std::string& folder, int patience)
    : m_file(open((folder + "/lock").c_str(), O_CREAT | O_RDWR, 0644))
{
    constexpr int kTries = 10; // in a second
    constexpr useconds_t kStep = 1000000 / kTries;

    if (m_file < 0)
    {
        return;
    }

    fcntl(m_file, F_SETFD, FD_CLOEXEC); // what an installer leaves running must not keep it

    for (int left = patience * kTries; !(m_mine = flock(m_file, LOCK_EX | LOCK_NB) == 0) && left > 0; --left)
    {
        usleep(kStep);
    }
}

FolderLock::~FolderLock()
{
    if (m_file >= 0)
    {
        close(m_file);
    }
}
