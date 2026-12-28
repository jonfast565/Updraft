#include "updraft/ipc/Reply.h"

namespace updraft::ipc
{

using base::Json;

Reply Reply::ok(Json r)
{
    Reply reply;
    reply.result = std::move(r);

    return reply;
}

Reply Reply::fail(std::string e)
{
    Reply reply;
    reply.error = e.empty() ? "failed" : std::move(e); // an empty error would read as success

    return reply;
}

} // namespace updraft::ipc
