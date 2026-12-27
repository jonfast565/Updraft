#include "OpenFile.h"

#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <cstddef>
#include <cstdio>

namespace updraft::macosx
{

bool OpenFile::write(const char* from, std::size_t count)
{
    while (count > 0)
    {
        const ssize_t n = ::write(m_fd, from, count);

        if (n <= 0)
        {
            return false;
        }

        from += n;
        count -= std::size_t(n);
    }

    return true;
}

} // namespace updraft::macosx
