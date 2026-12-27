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

void ScriptDocument::setArea(QQuickItem* area)
{
    if (area == m_area || !area)
    {
        return;
    }

    m_area = area;
    auto* held = area->property("textDocument").value<QQuickTextDocument*>();
    m_doc = held ? held->textDocument() : nullptr;

    if (!m_doc)
    {
        return;
    }

    m_highlighter = new ScriptHighlighter(m_doc);
    m_highlighter->setDark(m_dark);

    if (m_language)
    {
        m_highlighter->setLanguage(m_language);
    }
    else
    {
        m_highlighter->setInterpreter(m_interpreter);
    }

    connect(m_doc, &QTextDocument::blockCountChanged, this, &ScriptDocument::linesChanged);
    connect(m_doc, &QTextDocument::contentsChanged, this, &ScriptDocument::follow);
    connect(area, SIGNAL(cursorPositionChanged()), this, SLOT(follow()));
    emit areaChanged();
    emit linesChanged();
}

void ScriptDocument::setInterpreter(const QString& i)
{
    if (i == m_interpreter)
    {
        return;
    }

    m_interpreter = i;

    if (m_highlighter)
    {
        m_highlighter->setInterpreter(i);
    }

    dismiss();
    follow();
    emit interpreterChanged();
}

void ScriptDocument::setLanguage(std::shared_ptr<const CodeLanguage> language)
{
    m_language = std::move(language);

    if (m_highlighter)
    {
        m_highlighter->setLanguage(m_language);
    }

    dismiss();
    follow();
}

void ScriptDocument::setDark(bool d)
{
    if (d == m_dark)
    {
        return;
    }

    m_dark = d;

    if (m_highlighter)
    {
        m_highlighter->setDark(d);
    }

    emit darkChanged();
}

int ScriptDocument::line() const
{
    return m_doc ? cursor().blockNumber() + 1 : 1;
}

QTextCursor ScriptDocument::cursor() const
{
    if (!m_doc)
    {
        return {};
    }

    QTextCursor c(m_doc);
    const int start = m_area->property("selectionStart").toInt(), end = m_area->property("selectionEnd").toInt(),
              at = m_area->property("cursorPosition").toInt();
    const int last = std::max(0, m_doc->characterCount() - 1); // none at all while another text comes in
    c.setPosition(std::clamp(at == end ? start : end, 0, last));
    c.setPosition(std::clamp(at, 0, last), QTextCursor::KeepAnchor);
    return c;
}

void ScriptDocument::setCursor(const QTextCursor& c)
{
    if (c.hasSelection())
    {
        QMetaObject::invokeMethod(m_area, "select", c.anchor(), c.position());
    }
    else
    {
        m_area->setProperty("cursorPosition", c.position());
    }
}

void ScriptDocument::setText(const QString& text)
{
    dismiss();
    m_area->setProperty("text", text);
    m_doc->clearUndoRedoStacks();
    m_doc->setModified(false);
    m_area->setProperty("cursorPosition", 0);
}

void ScriptDocument::follow()
{
    if (!m_doc)
    {
        return;
    }

    m_brackets = ScriptEditing::bracketsAt(*m_doc, m_area->property("cursorPosition").toInt());

    if (!m_words.isEmpty())
    {
        const auto found = completions();
        offer(found.length || (m_suggests && startsWord()) ? found.words : QStringList(), m_pickFirst);
    }

    suggest();
    emit moved();
}

// ---- the keyboard ---------------------------------------------------------------------------------------------------

bool ScriptDocument::choosing(int key)
{
    const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
    if (m_choice < 0 && enter)
    {
        dismiss();
        return false;
    }

    switch (key)
    {
    case Qt::Key_Down:
        setChoice(m_choice + 1);
        return true;
    case Qt::Key_Up:
        setChoice(m_choice - 1);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Tab:
        take(m_words.value(std::max(0, m_choice)));
        return true;
    case Qt::Key_Escape:
        dismiss();
        return true;
    default:
        return false;
    }
}

bool ScriptDocument::key(int key, int modifiers)
{
    const auto m = Qt::KeyboardModifiers(modifiers) & ~Qt::KeypadModifier;
    const bool command = m & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier);

    if (!m_doc)
    {
        return false;
    }

    m_typedAt =
        !command && key > Qt::Key_Space && key < Qt::Key_Escape ? m_area->property("selectionStart").toInt() : -1;

    if (!m_words.isEmpty() && !command && choosing(key))
    {
        return true;
    }

    if (key == Qt::Key_F6)
    {
        emit leave(!m.testFlag(Qt::ShiftModifier));
        return true;
    }

    if (key == Qt::Key_Space && (m & (Qt::ControlModifier | Qt::MetaModifier)))
    {
        complete();
        return true;
    }

    if (key == Qt::Key_Backtab)
    {
        ScriptEditing::unindent(cursor(), m_indent);
        return true;
    }

    if (command)
    {
        return false;
    }

    QTextCursor c = cursor();

    if (key == Qt::Key_Tab)
    {
        ScriptEditing::tab(c, m_indent);
        return true;
    }

    if (key != Qt::Key_Return && key != Qt::Key_Enter)
    {
        return false;
    }

    ScriptEditing::newLine(
        c); // also with Shift, which would put in a line separator that no interpreter takes for a new line
    return true;
}

void ScriptDocument::toggleComment()
{
    ScriptEditing::toggleComment(cursor(), m_highlighter->language());
}

void ScriptDocument::goToLine(int line)
{
    setCursor(QTextCursor(m_doc->findBlockByNumber(std::clamp(line, 1, lines()) - 1)));
    m_area->forceActiveFocus();
}

// ---- completion -----------------------------------------------------------------------------------------------------

void ScriptDocument::offer(const QStringList& words, bool pickFirst)
{
    if (words == m_words && pickFirst == m_pickFirst)
    {
        return;
    }

    m_pickFirst = pickFirst;
    m_words = words;
    m_choice = pickFirst ? 0 : -1;
    emit wordsChanged();
}

code_edit::CodeLanguage::Completions ScriptDocument::completions() const
{
    const auto* language = m_highlighter->language();
    return language ? language->complete(m_doc->toPlainText(), cursor().position())
                    : code_edit::CodeLanguage::Completions();
}

void ScriptDocument::setSuggests(bool on)
{
    if (on == m_suggests)
    {
        return;
    }

    m_suggests = on;
    emit suggestsChanged();
}

// Whether a sign is before the cursor that words come after.
bool ScriptDocument::startsWord() const
{
    const int at = m_area->property("cursorPosition").toInt();
    return at > 0 && QStringLiteral("$/{!").contains(m_doc->characterAt(at - 1));
}

void ScriptDocument::suggest()
{
    const int at = m_area->property("cursorPosition").toInt();

    if (!m_suggests || m_typedAt < 0 || at != m_typedAt + 1)
    {
        return; // the letter is not there yet, or nothing was typed
    }

    m_typedAt = -1;
    const QChar typed = m_doc->characterAt(at - 1);
    const bool starts = startsWord();

    if (!m_words.isEmpty() || (!starts && !typed.isLetterOrNumber() && typed != u'_'))
    {
        return;
    }

    if (const auto found = completions(); starts || found.length >= 2)
    {
        offer(found.words, false);
    }
}

void ScriptDocument::complete()
{
    offer(completions().words);
}

void ScriptDocument::dismiss()
{
    offer({});
}

void ScriptDocument::setChoice(int i)
{
    m_choice = std::clamp(i, 0, std::max(0, int(m_words.size()) - 1));
    emit wordsChanged();
}

void ScriptDocument::take(const QString& word)
{
    QTextCursor c = cursor();
    c.clearSelection();
    const int typed = completions().length;
    dismiss();

    if (word.isEmpty())
    {
        return;
    }

    c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, typed);
    c.insertText(word);
}

// ---- problems -------------------------------------------------------------------------------------------------------

// From the column to the end of that word, quoted or not; without a column the line without its indent.
void ScriptDocument::setProblems(const QList<Problem>& problems)
{
    m_marks.clear();

    for (const Problem& p : problems)
    {
        const QTextBlock block = m_doc ? m_doc->findBlockByNumber(p.line - 1) : QTextBlock();

        if (!block.isValid())
        {
            continue;
        }

        const QString text = block.text();
        qsizetype from = 0, to = text.size();

        while (from < to && text[from].isSpace())
        {
            ++from;
        }

        while (to > from && text[to - 1].isSpace())
        {
            --to;
        }

        if (p.column > 1 && p.column <= to && !text[p.column - 1].isSpace())
        {
            from = p.column - 1;
            const QChar first = text[from];
            const bool quoted = first == u'"' || first == u'\'' || first == u'`';
            qsizetype end = from + 1;

            while (end < to && (quoted ? text[end] != first : !text[end].isSpace()))
            {
                ++end;
            }

            to = std::min(to, end + (quoted ? 1 : 0));
        }

        Mark m
        {
            QTextCursor(block),
            p.text,
            p.error
        };

        m.where.setPosition(block.position() + int(from));
        m.where.setPosition(block.position() + int(to), QTextCursor::KeepAnchor);
        m_marks << m;
    }

    emit problemsChanged();
}

QString ScriptDocument::problemAt(int position) const
{
    QStringList said;

    for (const Mark& m : m_marks)
    {
        if (position >= m.where.selectionStart() && position <= m.where.selectionEnd() && !said.contains(m.text))
        {
            said << m.text;
        }
    }

    return said.join(u'\n');
}

// ---- find and replace -----------------------------------------------------------------------------------------------

QString ScriptDocument::chosen() const
{
    const QString text = cursor().selectedText();
    return text.contains(QChar::ParagraphSeparator) ? QString() : text;
}

QString ScriptDocument::find(const QString& what, bool backwards, bool matchCase, bool fromHere)
{
    if (what.isEmpty())
    {
        return {};
    }

    const QTextCursor hit = ScriptEditing::find(*m_doc, cursor(), what, backwards, matchCase, fromHere);

    if (hit.isNull())
    {
        return tr("Not found");
    }

    setCursor(hit);
    return tr("%1 found").arg(ScriptEditing::count(*m_doc, what, matchCase));
}

QString ScriptDocument::replaceOne(const QString& what, const QString& with, bool matchCase)
{
    QTextCursor c = cursor();
    if (!what.isEmpty() && c.selectedText().compare(what, matchCase ? Qt::CaseSensitive : Qt::CaseInsensitive) == 0)
    {
        c.insertText(with);
        setCursor(c);
    }

    return find(what, false, matchCase, false);
}

QString ScriptDocument::replaceAll(const QString& what, const QString& with, bool matchCase)
{
    return tr("%1 replaced").arg(ScriptEditing::replaceAll(cursor(), what, with, matchCase));
}

// ---- the numbers ----------------------------------------------------------------------------------------------------

LineNumbers::LineNumbers(QQuickItem* parent)
    : QQuickPaintedItem(parent)
{
    connect(this, &LineNumbers::changed, this,
            [this]
            {
                update();
            });
}

void LineNumbers::setScript(ScriptDocument* s)
{
    if (s == m_script || !s)
    {
        return;
    }

    m_script = s;
    connect(s, &ScriptDocument::moved, this,
            [this]
            {
                update();
            });
    connect(s, &ScriptDocument::linesChanged, this,
            [this]
            {
                update();
            });
    connect(s, &ScriptDocument::problemsChanged, this,
            [this]
            {
                update();
            });
    emit changed();
}

int LineNumbers::firstAt(double y) const
{
    const QTextDocument* doc = m_script->document();
    int low = 0, high = doc->blockCount() - 1;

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
        const QRectF r = doc->documentLayout()->blockBoundingRect(b).translated(0, -m_offset);

        if (r.top() > height())
        {
            break;
        }

        if (wrong.contains(b.blockNumber()))
        {
            p->fillRect(QRectF(0, r.top(), 3, r.height()), m_wrong);
        }

        p->setPen(b.blockNumber() == now ? m_strong : m_color);
        p->drawText(QRectF(0, r.top(), width() - 8, r.height()), Qt::AlignRight | Qt::AlignTop,
                    QString::number(b.blockNumber() + 1));
    }
}

// ---- the waves ------------------------------------------------------------------------------------------------------

ProblemMarks::ProblemMarks(QQuickItem* parent)
    : QQuickPaintedItem(parent)
{
    connect(this, &ProblemMarks::changed, this,
            [this]
            {
                update();
            });
}

void ProblemMarks::setScript(ScriptDocument* s)
{
    if (s == m_script || !s)
    {
        return;
    }

    m_script = s;
    connect(s, &ScriptDocument::problemsChanged, this,
            [this]
            {
                update();
            });
    connect(s, &ScriptDocument::moved, this,
            [this]
            {
                update();
            });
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
