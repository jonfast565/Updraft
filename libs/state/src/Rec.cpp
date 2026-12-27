#include "Rec.h"

#include "updraft/db/Row.h"
#include "updraft/state/DownloadRecord.h"
#include "updraft/state/JobRecord.h"

namespace updraft
{

DownloadRecord Rec::download(const db::Row& r)
{
    DownloadRecord d;
    d.id = int(r.integer(0));
    d.url = r.text(1);
    d.dest = r.text(2);
    d.size = r.isNull(3) ? -1 : r.integer(3);
    d.received = r.integer(4);
    d.sha256 = r.text(5);
    d.state = r.text(6);
    d.attempts = int(r.integer(7));
    d.lastError = r.text(8);
    return d;
}

JobRecord Rec::job(const db::Row& r)
{
    JobRecord j;
    j.id = int(r.integer(0));
    j.product = r.text(1);
    j.kind = r.text(2);
    j.fromVer = r.text(3);
    j.toVer = r.text(4);
    j.state = r.text(5);
    j.progress = r.real(6);
    j.phase = r.text(7);
    j.error = r.text(8);
    j.started = time(r, 9);
    j.finished = time(r, 10);
    return j;
}

} // namespace updraft
