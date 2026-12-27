#include "updraft/uds/Journal.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/JournalEntry.h"
#include "updraft/uds/JournalSink.h"
#include "updraft/uds/RollbackReport.h"

#include <algorithm>
#include <cstdio>

namespace updraft::uds
{

Journal::Journal(JournalSink& sink, std::string backupDir)
    : m_sink(sink),
      m_backupDir(std::move(backupDir))
{
    // Continue numbering after any rows already stored (recovery of a partially written job).
    for (const JournalEntry& e : m_sink.load())
    {
        m_seq = std::max(m_seq, e.seq);
    }
}

int Journal::begin(const std::string& op, const std::vector<std::string>& args, const Undo::List& undo,
                   bool irreversible)
{
    JournalEntry entry;
    entry.seq = m_seq + 1;
    entry.op = op;
    base::Json array = base::Json::Array();

    for (const std::string& x : args)
    {
        array.push(x);
    }

    entry.argsJson = array.dump();
    entry.undoJson = base::Json(undo).dump();
    entry.status = irreversible ? "irreversible" : "pending";

    if (!m_sink.append(entry))
    {
        return 0;
    }

    m_seq = entry.seq;
    return entry.seq;
}

void Journal::markDone(int seq)
{
    if (seq > 0)
    {
        m_sink.setStatus(seq, "done");
    }
}

std::string Journal::newBackupPath(const std::string& hint)
{
    base::Fs::makeDirs(m_backupDir);
    std::string safe = hint.substr(hint.find_last_of('/') + 1);
    std::replace(safe.begin(), safe.end(), ':', '_');
    // A journal reopened for recovery starts counting again: never reuse a name an earlier backup still holds.
    std::string text;

    do
    {
        char n[16];
        std::snprintf(n, sizeof n, "%06d", ++m_backupCounter);
        text = m_backupDir + "/" + n + "_" + safe;
    } while (Files::existsAny(text));

    return text;
}

std::string Journal::describe(const JournalEntry& e)
{
    const auto args = base::Json::parse(e.argsJson);
    return e.op + " " + (args ? args->dump() : e.argsJson);
}

RollbackReport Journal::rollback()
{
    RollbackReport rep;

    const std::vector<JournalEntry> entries = m_sink.load();
    for (auto it = entries.rbegin(); it != entries.rend(); ++it)
    {
        const JournalEntry& entry = *it;

        if (entry.status == "undone")
        {
            continue;
        }

        if (entry.status == "irreversible")
        {
            rep.irreversible.push_back(describe(entry));
            continue;
        }

        bool allOk = true;
        const auto actions = base::Json::parse(entry.undoJson);

        if (!actions || !actions->isArray())
        {
            // a damaged row: say so rather than call it undone
            allOk = false;
            rep.warnings.push_back("undo of " + entry.op + " failed: its journal row cannot be read");
        }

        const base::Json::Array none;
        const base::Json::Array& list = actions && actions->isArray() ? actions->array() : none;
        for (auto a = list.rbegin(); a != list.rend(); ++a)
        {
            const std::string err = Undo::apply(*a);

            if (err.empty())
            {
                continue;
            }

            allOk = false;
            rep.warnings.push_back("undo of " + entry.op + " failed: " + err);
        }

        if (!allOk)
        {
            rep.ok = false;
            continue;
        }

        m_sink.setStatus(entry.seq, "undone");
        ++rep.entriesUndone;
    }

    std::string ignored;
    if (rep.ok && !m_backupDir.empty())
    {
        Files::removeTree(m_backupDir, &ignored);
    }

    return rep;
}

void Journal::commit()
{
    m_sink.clear();

    std::string ignored;
    if (!m_backupDir.empty())
    {
        Files::removeTree(m_backupDir, &ignored);
    }
}

} // namespace updraft::uds
