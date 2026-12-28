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
    const Handlers handlers = open.back();

    if (status)
    {
        handlers.onResponse({ status, {}, {} });
    }

    if (!body.empty())
    {
        handlers.onData(body);
    }

    const base::Error error;

    handlers.onDone(status ? nullptr : &error);
}
