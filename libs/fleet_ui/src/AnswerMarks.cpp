#include "updraft/fleet_ui/AnswerMarks.h"

#include <QSyntaxHighlighter>
#include <QTextDocument>

namespace updraft::fleet_ui
{

class AnswerMarks::Marker : public QSyntaxHighlighter
{
public:
    using QSyntaxHighlighter::QSyntaxHighlighter;
    QStringList words;
    QTextCharFormat format;

protected:
    void highlightBlock(const QString& text) override
    {
        for (const QString& w : words)
        {
            for (qsizetype at = text.indexOf(w); at >= 0; at = text.indexOf(w, at + w.size()))
            {
                setFormat(int(at), int(w.size()), format);
            }
        }
    }
};

AnswerMarks::AnswerMarks(QObject* parent)
    : QObject(parent)
{}

AnswerMarks::~AnswerMarks() = default;

void AnswerMarks::setDocument(QQuickTextDocument* d)
{
    if (d == m_document)
    {
        return;
    }

    m_document = d;
    m_marker = d && d->textDocument() ? new Marker(d->textDocument()) : nullptr;
    mark();
}

void AnswerMarks::setWords(const QStringList& words)
{
    if (words == m_words)
    {
        return;
    }

    m_words = words;
    mark();
}

void AnswerMarks::setColor(const QColor& c)
{
    if (c == m_color)
    {
        return;
    }

    m_color = c;
    mark();
}

// A moment later: marking counts as a change of the text, and it is a change of the text that brings new words.
void AnswerMarks::mark()
{
    emit changed();

    if (m_waiting)
    {
        return;
    }

    m_waiting = true;
    QMetaObject::invokeMethod(this, &AnswerMarks::show, Qt::QueuedConnection);
}

void AnswerMarks::show()
{
    m_waiting = false;

    if (!m_marker)
    {
        return;
    }

    m_marker->words = m_words;
    m_marker->format.setForeground(m_color);
    m_marker->format.setFontUnderline(true);
    m_marker->rehighlight();
}

} // namespace updraft::fleet_ui
