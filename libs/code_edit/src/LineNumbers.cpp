#include "updraft/code_edit/LineNumbers.h"

#include "updraft/code_edit/ScriptDocument.h"

#include <QAbstractTextDocumentLayout>
#include <QFontMetricsF>
#include <QPainter>
#include <QQuickTextDocument>
#include <QSet>
#include <QTextBlock>
#include <QTextLayout>

namespace updraft::code_edit
{

LineNumbers::LineNumbers(QQuickItem* parent)
    : QQuickPaintedItem(parent)
{
    const auto onChanged = [this]
    {
        update();
    };

    connect(this, &LineNumbers::changed, this, onChanged);
}

void LineNumbers::setScript(ScriptDocument* s)
{
    if (s == m_script || !s)
    {
        return;
    }

    m_script = s;

    const auto onMoved = [this]
    {
        update();
    };

    connect(s, &ScriptDocument::moved, this, onMoved);

    const auto onLinesChanged = [this]
    {
        update();
    };

    connect(s, &ScriptDocument::linesChanged, this, onLinesChanged);

    const auto onProblemsChanged = [this]
    {
        update();
    };

    connect(s, &ScriptDocument::problemsChanged, this, onProblemsChanged);
    emit changed();
}

int LineNumbers::firstAt(double y) const
{
    const QTextDocument* doc = m_script->document();
    int low = 0;

    int high = doc->blockCount() - 1;
    while (low < high)
    {
        const int middle = (low + high) / 2;
        if (doc->documentLayout()->blockBoundingRect(doc->findBlockByNumber(middle)).bottom() <= y)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }

    return low;
}

void LineNumbers::paint(QPainter* p)
{
    const QTextDocument* doc = m_script ? m_script->document() : nullptr;

    if (!doc)
    {
        return;
    }

    p->setFont(m_font);

    const int now = m_script->line() - 1;
    QSet<int> wrong;

    for (const auto& m : m_script->marks())
    {
        if (m.error)
        {
            wrong.insert(doc->findBlock(m.where.selectionStart()).blockNumber());
        }
    }

    for (QTextBlock b = doc->findBlockByNumber(firstAt(m_offset)); b.isValid(); b = b.next())
    {
        const QRectF translated = doc->documentLayout()->blockBoundingRect(b).translated(0, -m_offset);

        if (translated.top() > height())
        {
            break;
        }

        if (wrong.contains(b.blockNumber()))
        {
            p->fillRect(QRectF(0, translated.top(), 3, translated.height()), m_wrong);
        }

        p->setPen(b.blockNumber() == now ? m_strong : m_color);
        p->drawText(QRectF(0, translated.top(), width() - 8, translated.height()), Qt::AlignRight | Qt::AlignTop,
                    QString::number(b.blockNumber() + 1));
    }
}

} // namespace updraft::code_edit
