#include "updraft/ipc/Reply.h"

namespace updraft::ipc
{

using base::Json;

Reply Reply::ok(Json r)
{
    Reply x;
    x.result = std::move(r);
    return x;
}

Reply Reply::fail(std::string e)
{
    Reply x;
    x.error = e.empty() ? "failed" : std::move(e); // an empty error would read as success
    return x;
}

} // namespace updraft::ipc
