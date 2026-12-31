#include "updraft/fleet_forms/RuleDocument.h"

#include "updraft/qt_convert/QtText.h"
#include "updraft/rule_lang/RuleCompletion.h"

#include <QQuickTextDocument>
#include <QTextCursor>

#include <algorithm>

namespace updraft::fleet_ui
{

void RuleDocument::setArea(QQuickItem* area)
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

    m_highlighter = new RuleHighlighter(m_doc);
    m_highlighter->setDark(m_dark);
    connect(m_doc, &QTextDocument::contentsChange, this, &RuleDocument::typed);
    connect(area, SIGNAL(cursorPositionChanged()), this, SLOT(follow()));
    emit areaChanged();
}

void RuleDocument::setDark(bool d)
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

int RuleDocument::cursor() const
{
    return m_area ? m_area->property("cursorPosition").toInt() : 0;
}

fleet::Completion RuleDocument::completion(int position) const
{
    const std::string before = m_doc->toPlainText().left(position).toStdString();

    return m_onlyCondition ? fleet::RuleCompletion::inCondition(before) : fleet::RuleCompletion::at(before);
}

// Words come as one types a name; anything pasted or put in from outside brings none.
void RuleDocument::typed(int position, int, int added)
{
    if (added != 1 || !m_area->hasActiveFocus())
    {
        return;
    }

    const QChar character = m_doc->characterAt(position);
    if (!character.isLetterOrNumber() && character != u'.')
    {
        return dismiss();
    }

    const auto found = completion(position + 1);

    offer(found.prefixLength > 0 ? QtText::fromStd(found.items) : QStringList());
}

void RuleDocument::follow()
{
    if (m_words.isEmpty())
    {
        return;
    }

    const auto found = completion(cursor());

    offer(found.prefixLength > 0 ? QtText::fromStd(found.items) : QStringList());
}

void RuleDocument::offer(const QStringList& words)
{
    if (words == m_words)
    {
        return;
    }

    m_words = words;
    m_choice = 0;
    emit wordsChanged();
}

void RuleDocument::choose(int i)
{
    m_choice = std::clamp(i, 0, std::max(0, int(m_words.size()) - 1));
    emit wordsChanged();
}

bool RuleDocument::key(int key, int modifiers)
{
    const auto keyboardModifiers = Qt::KeyboardModifiers(modifiers) & ~Qt::KeypadModifier;

    if (!m_doc)
    {
        return false;
    }

    if (key == Qt::Key_Space && (keyboardModifiers & (Qt::ControlModifier | Qt::MetaModifier)))
    {
        offer(QtText::fromStd(completion(cursor()).items));
        return true;
    }

    if (m_words.isEmpty() || (keyboardModifiers & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier)))
    {
        return false;
    }

    switch (key)
    {
    case Qt::Key_Down:
        choose(m_choice + 1);
        return true;
    case Qt::Key_Up:
        choose(m_choice - 1);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Tab:
        take(m_words.value(m_choice));
        return true;
    case Qt::Key_Escape:
        dismiss();
        return true;
    default:
        return false;
    }
}

void RuleDocument::take(const QString& word)
{
    const int at = cursor();
    const int typed = completion(at).prefixLength;

    dismiss();

    if (word.isEmpty())
    {
        return;
    }

    QTextCursor textCursor(m_doc);

    textCursor.setPosition(at - typed);
    textCursor.setPosition(at, QTextCursor::KeepAnchor);
    textCursor.insertText(word);
    dismiss();
}

} // namespace updraft::fleet_ui
