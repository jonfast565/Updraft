#include "FakeHttp.h"

#include "updraft/io/HttpResponse.h"

#include <cstring>
#include <string>

using namespace updraft::io;

void FakeHttp::complete(const std::string& body, int status)
{
    if (last->aborted)
    {
        return;
    }

    HttpResponse response;
    response.status = status;

    last->h.onResponse(response);

    if (!body.empty() && !last->h.onData(body))
    {
        last->h.onDone(nullptr);
        return;
    }

    last->h.onDone(nullptr);
}
