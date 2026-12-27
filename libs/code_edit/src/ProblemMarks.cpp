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
        const QTextBlock b = doc->findBlock(m.where.selectionStart());
        const QTextLine line =
            b.isValid() && b.layout() && b.layout()->lineCount() ? b.layout()->lineAt(0) : QTextLine();

        if (!line.isValid())
        {
            continue;
        }

        const QRectF r = doc->documentLayout()->blockBoundingRect(b).translated(-m_offset);

        if (r.bottom() < 0 || r.top() > height())
        {
            continue;
        }

        const double from = r.left() + line.cursorToX(m.where.selectionStart() - b.position());
        const double to =
            std::min(width(), r.left() + std::max(line.cursorToX(m.where.selectionEnd() - b.position()), 6.0));
        QPolygonF wave;

        for (double x = std::max(from, -4.0); x <= to; x += 2)
        {
            wave << QPointF(x, r.bottom() - 1 - (wave.size() % 2 ? 2 : 0));
        }

        p->setPen(QPen(m.error ? m_error : m_warning, 1));
        p->drawPolyline(wave);
    }
}

} // namespace updraft::code_edit
