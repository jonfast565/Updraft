#include "TarFormat.h"

#include <cstring>

namespace updraft::pkg
{

TarFormat::quint64 TarFormat::sumHeader(const char* h)
{
    quint64 s = 0;

    for (int i = 0; i < kBlock; ++i)
    {
        s += (i >= 148 && i < 156) ? ' ' : static_cast<unsigned char>(h[i]);
    }

    return s;
}

} // namespace updraft::pkg
