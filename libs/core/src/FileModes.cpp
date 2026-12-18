#include "updraft/core/FileModes.h"

namespace updraft {

namespace {
struct Bit { int mode; QFileDevice::Permission perm; };
constexpr Bit kBits[] = {
    {0400, QFileDevice::ReadOwner}, {0200, QFileDevice::WriteOwner}, {0100, QFileDevice::ExeOwner},
    {0040, QFileDevice::ReadGroup}, {0020, QFileDevice::WriteGroup}, {0010, QFileDevice::ExeGroup},
    {0004, QFileDevice::ReadOther}, {0002, QFileDevice::WriteOther}, {0001, QFileDevice::ExeOther},
};
} // namespace

QFileDevice::Permissions permissionsFromMode(int mode)
{
    QFileDevice::Permissions p;
    for (const Bit &b : kBits) if (mode & b.mode) p |= b.perm;
    return p;
}

int modeFromPermissions(QFileDevice::Permissions p)
{
    int m = 0;
    for (const Bit &b : kBits) if (p & b.perm) m |= b.mode;
    return m;
}

int normalizedMode(int mode, bool isDir) { return (isDir || (mode & 0111)) ? 0755 : 0644; }

} // namespace updraft
