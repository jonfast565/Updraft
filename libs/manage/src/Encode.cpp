#include "Encode.h"

#include "Kind.h"
#include "updraft/sealed/ByteWriter.h"

namespace updraft::manage
{

void Encode::put(sealed::ByteWriter& w, const Process& p)
{
    w.u64(p.pid).u64(p.parent).u64(p.started).u64(p.cpuMs).u64(p.memory).text(p.user).text(p.name).text(p.command).text(
        p.fixed);
}

std::string Encode::operator()(const M::ReadLog& m) const
{
    const LogFilter& f = m.filter;
    return sealed::ByteWriter(kReadLog)
        .u32(m.id)
        .u32(f.minutes)
        .u8(of(f.level))
        .text(f.source)
        .text(f.text)
        .u32(f.most)
        .u8(f.follow)
        .take();
}

} // namespace updraft::manage
