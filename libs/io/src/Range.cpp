#include "Range.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <netinet/in.h>
#include <sys/socket.h>
#endif
#include <span>

namespace updraft::io
{

bool Range::holds(std::span<const unsigned char> a) const
{
    for (int i = 0; i < bits; ++i)
    {
        const auto at = std::size_t(i / 8);
        const unsigned char want = at < start.size() ? start[at] : 0;
        if (((want ^ a[at]) >> (7 - i % 8)) & 1)
        {
            return false;
        }
    }

    return true;
}

} // namespace updraft::io
