#include "ScriptedHttp.h"

#include "updraft/base/Error.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"

using namespace updraft;

void ScriptedHttp::answer(int status, const std::string& body)
{
    const Handlers h = open.back();

    if (status)
    {
        h.onResponse({ status, {}, {} });
    }

    if (!body.empty())
    {
        h.onData(body);
    }

    const base::Error e;
    h.onDone(status ? nullptr : &e);
}
