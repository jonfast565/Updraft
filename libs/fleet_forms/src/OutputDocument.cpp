#include "updraft/fleet_forms/OutputDocument.h"

#include <QJsonObject>
#include <QQuickTextDocument>

namespace updraft::fleet_ui
{

void OutputDocument::setArea(QQuickItem* area)
{
    if (!area || area == m_area)
    {
        return;
    }

    m_area = area;

    const auto* held = area->property("textDocument").value<QQuickTextDocument*>();

    m_doc = held ? held->textDocument() : nullptr;

    if (m_doc)
    {
        m_doc->setUndoRedoEnabled(false);
    }

    rewrite();
    emit changed();
}

void OutputDocument::setColors(const QList<QColor>& colors)
{
    if (colors == m_colors)
    {
        return;
    }

    m_colors = colors;
    rewrite();
    emit changed();
}

// The same beginning and more after it is written on; anything else is another output.
void OutputDocument::setChunks(const QJsonArray& chunks)
{
    const qsizetype had = m_chunks.size();
    const bool more =
        had > 0 && chunks.size() >= had && chunks.first() == m_chunks.first() && chunks[had - 1] == m_chunks.last();

    m_chunks = chunks;
    more ? write(had) : rewrite();
    emit changed();
    emit grew();
}

void OutputDocument::rewrite()
{
    if (!m_doc)
    {
        return;
    }

    m_doc->clear();
    m_out = m_err = {};
    write(0);
}

void OutputDocument::write(qsizetype from)
{
    if (!m_doc)
    {
        return;
    }

    QTextCursor cursor(m_doc);

    cursor.movePosition(QTextCursor::End);

    for (qsizetype i = from; i < m_chunks.size(); ++i)
    {
        const QJsonObject chunk = m_chunks[i].toObject();
        const QString stream = chunk.value(u"stream").toString();

        if (stream == u"file")
        {
            continue; // not text
        }

        for (const AnsiText::Run& run : (stream == u"err" ? m_err : m_out).take(chunk.value(u"data").toString()))
        {
            put(&cursor, run);
        }
    }
}

void OutputDocument::put(QTextCursor* at, const AnsiText::Run& run) const
{
    if (run.again)
    {
        at->movePosition(QTextCursor::StartOfBlock, QTextCursor::KeepAnchor);
        at->removeSelectedText();
    }

    QTextCharFormat how;

    if (run.color >= 0 && run.color < m_colors.size())
    {
        how.setForeground(m_colors[run.color]);
    }

    if (run.bold)
    {
        how.setFontWeight(QFont::Bold);
    }

    at->insertText(run.text, how);
}

} // namespace updraft::fleet_ui
