#include "Folder.h"

#include "support/Url.h"
#include "updraft/bundle/BundleMaker.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"

using namespace updraft;

bundle::BundleMaker::Options Folder::options(std::map<std::string, std::vector<std::string>> entries) const
{
    return
    {
        std::move(entries),
        "cmd-1",
        "abcdef01",
        root + "/state",
        { key.publicKey },
        sign(),
        2048 * 1024,
        nullptr
    };
}
