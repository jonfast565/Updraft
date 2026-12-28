#include "Placer.h"

#include "Paths.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Undo.h"

#include <cmath>

namespace updraft::uds
{

OpOutcome Placer::run()
{
    Undo::List undo;
    std::vector<std::string> created;

    env.addDirUndo(Paths::absoluteFolder(dest), &undo, &created);

    const bool existed = Files::existsAny(dest);

    if (!env.protectFile(dest, &undo, &err))
    {
        return OpOutcome::fail(err);
    }

    // A locked file (a running executable) cannot be overwritten, but it can be renamed: move the old one aside,
    // write the new one, and leave the old one to be deleted once nothing holds it (or after a restart).
    if (existed && plainFile() && env.isBusy(dest))
    {
        aside = OpEnv::asideName(dest);
        undo.push_back(Undo::removeFile(aside));
    }

    if (!env.record(op, { dest }, undo))
    {
        return env.abortOutcome();
    }

    if (!aside.empty() && !Files::rename(dest, aside))
    {
        return OpOutcome::fail("cannot move locked file " + dest + " aside");
    }

    if (!install() && !retryAside(existed))
    {
        return OpOutcome::fail(err);
    }

    env.done();

    if (!aside.empty())
    {
        env.deferCleanup(aside);
    }

    for (const std::string& d : created)
    {
        env.logInstall("dir", d);
    }

    env.logInstall("file", dest, sha);
    return {};
}

bool Placer::install()
{
    const auto onChunk = [this](std::int64_t n)
    {
        written += n;

        if (meter)
        {
            meter->add(n, item);
        }
    };

    return Files::installFile(src, dest, sha, mode, &err, onChunk);
}

bool Placer::retryAside(bool existed)
{
    if (!aside.empty() || !existed || !Files::isFile(dest) || base::Text::contains(err, "checksum"))
    {
        return false;
    }

    aside = OpEnv::asideName(dest);

    if (!Files::rename(dest, aside))
    {
        aside.clear();
        return false;
    }

    err.clear();

    if (meter)
    {
        meter->done -= written; // the retry writes it all again
    }

    written = 0;

    if (install())
    {
        return true;
    }

    Files::rename(aside, dest);
    return false;
}

} // namespace updraft::uds
