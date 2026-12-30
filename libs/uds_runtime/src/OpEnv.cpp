#include "updraft/uds/OpEnv.h"

#include "updraft/uds/OpOutcome.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Strings.h"
#include "updraft/uds/Undo.h"

#include <algorithm>

namespace updraft::uds
{

using base::Fs;

bool OpEnv::isBusy(const std::string& p) const
{
    const std::string clean = Fs::cleanPath(p);
    for (const std::string& b : opt.fault.busyPaths)
    {
        if (Fs::cleanPath(b) == clean)
        {
            return true;
        }
    }

    return false;
}

std::string OpEnv::payloadDir() const
{
    return opt.payloadDir;
}

bool OpEnv::insideInstDir(const std::string& p) const
{
    const auto plain = [this](const std::string& s)
    {
        const std::string clean = Fs::cleanPath(Strings::normalizePath(s));

        return os == "windows" ? base::Text::lower(clean) : clean;
    };

    const std::string inst = plain(var("INSTDIR"));
    const std::string path = plain(p);

    return !inst.empty() && (path == inst || path.starts_with(inst + '/'));
}

std::string OpEnv::asideName(const std::string& p)
{
    for (int n = 1;; ++n)
    {
        const std::string cand = p + ".updraft-old-" + std::to_string(n);
        if (!Files::exists(cand))
        {
            return cand;
        }
    }
}

void OpEnv::deferCleanup(const std::string& aside)
{
    const std::string original = aside.substr(0, aside.rfind(".updraft-old-"));
    if (!isBusy(aside) && !isBusy(original) && Files::removeFileOrLink(aside))
    {
        return;
    }

    logInstall("pending_delete", aside);
    Files::deleteAtReboot(aside);
    setVar("REBOOT_REQUIRED", "1");
    inUse.push_back(aside);
}

std::string OpEnv::path(const std::string& p) const
{
    std::string normalizePath = Strings::normalizePath(p);

    const std::u16string wide = base::Text::toUtf16(normalizePath);

    // absolute as QFileInfo judged it ('/' or a ":" resource path), or a drive letter
    const bool absolute =
        normalizePath.starts_with('/') || normalizePath.starts_with(':') || (wide.size() > 1 && wide[1] == u':');
    if (!absolute)
    {
        normalizePath = (outDir().empty() ? var("INSTDIR") : outDir()) + '/' + normalizePath;
    }

    return Fs::cleanPath(normalizePath);
}

void OpEnv::done()
{
    journal.markDone(lastSeq);

    for (const std::string& d : pendingDirs)
    {
        logInstall("dir", d);
    }

    pendingDirs.clear();
}

bool OpEnv::record(const std::string& op, const std::vector<std::string>& args, const Undo::List& undo,
                   bool irreversible)
{
    pendingDirs.clear();
    lastSeq = journal.begin(op, args, undo, irreversible);

    if (lastSeq == 0)
    {
        journalError = "cannot write the install journal";
        return false;
    }

    const int thisRow = rows++;
    const bool crashHere = (opt.fault.crashAtRow >= 0 && opt.fault.crashAtRow == thisRow) ||
                           (opt.fault.crashAtOp == opIndex && opt.fault.crashBeforeExecute);

    if (crashHere)
    {
        crashed = true;
    }

    return !crashHere;
}

OpOutcome OpEnv::abortOutcome() const
{
    OpOutcome outcome;
    outcome.ok = false;
    outcome.crash = crashed;
    outcome.error = crashed ? std::string("injected crash") : journalError;

    return outcome;
}

bool OpEnv::protectFile(const std::string& path, Undo::List* undo, std::string* err)
{
    const auto fail = [&](const char* why)
    {
        if (err)
        {
            *err = path + why;
        }

        return false;
    };

    if (Files::isLink(path))
    {
        return fail(" is a symlink; refusing to overwrite");
    }

    if (Files::isDir(path))
    {
        return fail(" is a directory");
    }

    if (const std::string why = packaged().refusal(path, PackagedFiles::Change::Edit); !why.empty())
    {
        if (err)
        {
            *err = why;
        }

        return false;
    }

    if (!Files::exists(path))
    {
        undo->push_back(Undo::removeFile(path));
        return true;
    }

    const std::string backup = journal.newBackupPath(Files::fileName(path));

    if (!Files::copyFileDurable(path, backup, err))
    {
        return false;
    }

    undo->push_back(Undo::restoreFile(path, backup, Files::modeOf(path)));
    return true;
}

bool OpEnv::beginWrite(const std::string& op, const std::vector<std::string>& args, const std::string& path,
                       bool* existed, OpOutcome* out)
{
    Undo::List undo;
    std::vector<std::string> created;
    std::string err;

    addDirUndo(Files::folderOf(path), &undo, &created);

    *existed = Files::existsAny(path);

    if (!protectFile(path, &undo, &err))
    {
        *out = OpOutcome::fail(err);

        return false;
    }

    if (!record(op, args, undo))
    {
        *out = abortOutcome();

        return false;
    }

    pendingDirs = created;
    return true;
}

void OpEnv::addDirUndo(const std::string& dir, Undo::List* undo, std::vector<std::string>* created) const
{
    for (const std::string& d : Files::missingDirs(dir))
    {
        if (std::find(created->begin(), created->end(), d) != created->end())
        {
            continue;
        }

        created->push_back(d);
        undo->push_back(Undo::removeDir(d));
    }
}

} // namespace updraft::uds
