#include "Rec.h"

#include "updraft/db/Row.h"
#include "updraft/state/DownloadRecord.h"
#include "updraft/state/JobRecord.h"

namespace updraft
{

DownloadRecord Rec::download(const db::Row& r)
{
    DownloadRecord record;
    record.id = int(r.integer(0));
    record.url = r.text(1);
    record.dest = r.text(2);
    record.size = r.isNull(3) ? -1 : r.integer(3);
    record.received = r.integer(4);
    record.sha256 = r.text(5);
    record.state = r.text(6);
    record.attempts = int(r.integer(7));
    record.lastError = r.text(8);

    return record;
}

JobRecord Rec::job(const db::Row& r)
{
    JobRecord record;
    record.id = int(r.integer(0));
    record.product = r.text(1);
    record.kind = r.text(2);
    record.fromVer = r.text(3);
    record.toVer = r.text(4);
    record.state = r.text(5);
    record.progress = r.real(6);
    record.phase = r.text(7);
    record.error = r.text(8);
    record.started = time(r, 9);
    record.finished = time(r, 10);

    return record;
}

} // namespace updraft
