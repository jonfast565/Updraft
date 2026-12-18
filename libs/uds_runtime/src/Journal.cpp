#include "updraft/uds/Journal.h"
#include "updraft/uds/FsUtil.h"
#include "updraft/uds/Undo.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>

namespace updraft::uds {

Journal::Journal(JournalSink &sink, QString backupDir)
    : m_sink(sink), m_backupDir(std::move(backupDir))
{
    // Continue numbering after any rows already stored (recovery of a partially written job).
    for (const JournalEntry &e : m_sink.load()) m_seq = std::max(m_seq, e.seq);
}

int Journal::begin(const QString &op, const QStringList &args, const QJsonArray &undo, bool irreversible)
{
    JournalEntry e;
    e.seq = m_seq + 1;
    e.op = op;
    e.argsJson = QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(args)).toJson(QJsonDocument::Compact));
    e.undoJson = QString::fromUtf8(QJsonDocument(undo).toJson(QJsonDocument::Compact));
    e.status = irreversible ? QStringLiteral("irreversible") : QStringLiteral("pending");
    if (!m_sink.append(e)) return 0;
    m_seq = e.seq;
    return e.seq;
}

void Journal::markDone(int seq)
{
    if (seq > 0) m_sink.setStatus(seq, QStringLiteral("done"));
}

QString Journal::newBackupPath(const QString &hint)
{
    QDir().mkpath(m_backupDir);
    QString safe = QFileInfo(hint).fileName();
    safe.replace(QLatin1Char(':'), QLatin1Char('_'));
    // A journal reopened for recovery starts counting again: never reuse a name an earlier backup still holds.
    QString p;
    do p = QStringLiteral("%1/%2_%3").arg(m_backupDir).arg(++m_backupCounter, 6, 10, QLatin1Char('0')).arg(safe);
    while (QFileInfo::exists(p));
    return p;
}

RollbackReport Journal::rollback()
{
    RollbackReport rep;
    QList<JournalEntry> entries = m_sink.load();
    for (int i = int(entries.size()) - 1; i >= 0; --i) {
        const JournalEntry &e = entries[i];
        if (e.status == u"undone") continue;
        if (e.status == u"irreversible") {
            rep.irreversible << QStringLiteral("%1 %2").arg(e.op, QString::fromUtf8(QJsonDocument::fromJson(e.argsJson.toUtf8()).toJson(QJsonDocument::Compact)));
            continue;
        }
        const QJsonArray actions = QJsonDocument::fromJson(e.undoJson.toUtf8()).array();
        bool allOk = true;
        for (int a = int(actions.size()) - 1; a >= 0; --a) {
            const QString err = undo::apply(actions[a].toObject());
            if (!err.isEmpty()) {
                allOk = false;
                rep.warnings << QStringLiteral("undo of %1 failed: %2").arg(e.op, err);
            }
        }
        if (allOk) {
            m_sink.setStatus(e.seq, QStringLiteral("undone"));
            ++rep.entriesUndone;
        } else {
            rep.ok = false;
        }
    }
    if (rep.ok && !m_backupDir.isEmpty()) {
        QString ignored;
        fsu::removeTree(m_backupDir, &ignored);
    }
    return rep;
}

void Journal::commit()
{
    m_sink.clear();
    if (!m_backupDir.isEmpty()) {
        QString ignored;
        fsu::removeTree(m_backupDir, &ignored);
    }
}

} // namespace updraft::uds
