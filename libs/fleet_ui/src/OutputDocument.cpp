#include "updraft/fleet_ui/OutputDocument.h"

#include <QJsonObject>
#include <QQuickTextDocument>
#include <QTextCursor>

namespace updraft::fleet_ui {

void OutputDocument::setArea(QQuickItem *area)
{
    if (!area || area == m_area) return;
    m_area = area;
    const auto *held = area->property("textDocument").value<QQuickTextDocument *>();
    m_doc = held ? held->textDocument() : nullptr;
    if (m_doc) m_doc->setUndoRedoEnabled(false);
    rewrite();
    emit changed();
}

void OutputDocument::setError(const QColor &c)
{
    if (c == m_error) return;
    m_error = c;
    rewrite();
    emit changed();
}

// The same beginning and more after it is written on; anything else is another output.
void OutputDocument::setChunks(const QJsonArray &chunks)
{
    const qsizetype had = m_chunks.size();
    const bool more = had > 0 && chunks.size() >= had && chunks.first() == m_chunks.first() && chunks[had - 1] == m_chunks.last();
    m_chunks = chunks;
    more ? write(had) : rewrite();
    emit changed();
    emit grew();
}

void OutputDocument::rewrite()
{
    if (!m_doc) return;
    m_doc->clear();
    write(0);
}

void OutputDocument::write(qsizetype from)
{
    if (!m_doc) return;
    QTextCursor c(m_doc);
    c.movePosition(QTextCursor::End);
    QTextCharFormat out, err;
    err.setForeground(m_error);
    for (qsizetype i = from; i < m_chunks.size(); ++i) {
        const QJsonObject chunk = m_chunks[i].toObject();
        const QString stream = chunk.value(u"stream").toString();
        if (stream == u"file") continue;   // not text
        c.insertText(chunk.value(u"data").toString(), stream == u"err" ? err : out);
    }
}

} // namespace updraft::fleet_ui
