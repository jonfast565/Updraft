#include "updraft/code_edit/ProblemMarks.h"

#include "updraft/code_edit/ScriptDocument.h"

#include <QAbstractTextDocumentLayout>
#include <QFontMetricsF>
#include <QPainter>
#include <QQuickTextDocument>
#include <QSet>
#include <QTextBlock>
#include <QTextLayout>

#include <algorithm>

namespace updraft::code_edit
{

ProblemMarks::ProblemMarks(QQuickItem* parent)
    : QQuickPaintedItem(parent)
{
    const auto onChanged = [this]
    {
        update();
    };

    connect(this, &ProblemMarks::changed, this, onChanged);
}

void ProblemMarks::setScript(ScriptDocument* s)
{
    if (s == m_script || !s)
    {
        return;
    }

    m_script = s;

    const auto onProblemsChanged = [this]
    {
        update();
    };

    connect(s, &ScriptDocument::problemsChanged, this, onProblemsChanged);

    const auto onMoved = [this]
    {
        update();
    };

    connect(s, &ScriptDocument::moved, this, onMoved);
    emit changed();
}

void ProblemMarks::paint(QPainter* p)
{
    const QTextDocument* doc = m_script ? m_script->document() : nullptr;

    if (!doc)
    {
        return;
    }

    for (const auto& m : m_script->marks())
    {
        const QTextBlock block = doc->findBlock(m.where.selectionStart());
        const QTextLine line =
            block.isValid() && block.layout() && block.layout()->lineCount() ? block.layout()->lineAt(0) : QTextLine();

        if (!line.isValid())
        {
            continue;
        }

        const QRectF translated = doc->documentLayout()->blockBoundingRect(block).translated(-m_offset);

        if (translated.bottom() < 0 || translated.top() > height())
        {
            continue;
        }

        const double from = translated.left() + line.cursorToX(m.where.selectionStart() - block.position());
        const double to = std::min(
            width(), translated.left() + std::max(line.cursorToX(m.where.selectionEnd() - block.position()), 6.0));
        QPolygonF wave;

        for (double x = std::max(from, -4.0); x <= to; x += 2)
        {
            wave << QPointF(x, translated.bottom() - 1 - (wave.size() % 2 ? 2 : 0));
        }

        p->setPen(QPen(m.error ? m_error : m_warning, 1));
        p->drawPolyline(wave);
    }
}

} // namespace updraft::code_edit
