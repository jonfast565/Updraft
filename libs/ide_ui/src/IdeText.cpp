#include "updraft/ide_ui/IdeText.h"

#include <QTextBlock>

namespace updraft::ide_ui
{

IdeText::IdeText(QObject* parent)
    : QObject(parent),
      m_own(new QTextDocument(this)),
      m_cursor(m_own)
{
    follow(m_own);
}

void IdeText::follow(QTextDocument* doc)
{
    connect(doc, &QTextDocument::contentsChanged, this, &IdeText::edited);
    connect(doc, &QTextDocument::modificationChanged, this, &IdeText::modifiedChanged);
}

void IdeText::showIn(code_edit::ScriptDocument* editor)
{
    if (!editor || !editor->document() || editor == m_editor)
    {
        return;
    }

    const QString held = text();
    const bool changed = modified();
    const int at = line();
    m_own->disconnect(this);
    m_editor = editor;
    editor->setText(held);
    moveTo(at);
    setModified(changed);
    follow(editor->document());
    connect(editor, &code_edit::ScriptDocument::moved, this, &IdeText::moved);
}

void IdeText::setText(const QString& text)
{
    if (m_editor && m_editor->document())
    {
        return m_editor->setText(text);
    }

    m_own->setPlainText(text);
    m_own->setModified(false);
    m_cursor = QTextCursor(m_own);
}

void IdeText::setCursor(const QTextCursor& c)
{
    if (m_editor && m_editor->document())
    {
        return m_editor->setCursor(c);
    }

    m_cursor = c;
    emit moved();
}

void IdeText::moveTo(int line)
{
    const QTextBlock block = doc()->findBlockByNumber(line - 1);
    if (block.isValid())
    {
        setCursor(QTextCursor(block));
    }
}

// From the bottom up, so that the lines above keep their numbers.
void IdeText::apply(const std::vector<uds::FormSource::Edit>& edits)
{
    QTextCursor c(doc());
    c.beginEditBlock();

    for (auto e = edits.rbegin(); e != edits.rend(); ++e)
    {
        const QTextBlock block = doc()->findBlockByNumber(e->line - 1);
        QStringList lines;

        for (const std::string& l : e->lines)
        {
            lines << QString::fromStdString(l);
        }

        c.setPosition(block.position());
        c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);

        if (lines.isEmpty() && !c.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor))
        {
            // the last line: with the break before it
            c.setPosition(qMax(0, block.position() - 1));
            c.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
        }

        c.insertText(lines.join(u'\n'));
    }

    c.endEditBlock();
}

void IdeText::step(bool forward)
{
    QTextCursor c = cursor();

    if (forward)
    {
        doc()->redo(&c);
    }
    else
    {
        doc()->undo(&c);
    }

    setCursor(c);
}

} // namespace updraft::ide_ui
