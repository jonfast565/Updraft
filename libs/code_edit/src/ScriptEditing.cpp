#include "updraft/code_edit/ScriptEditing.h"

#include "updraft/code_edit/ScriptLineData.h"

#include <QTextBlock>

namespace updraft::code_edit
{

void ScriptEditing::forLines(const QTextCursor& chosen, const std::function<void(QTextCursor&)>& change)
{
    QTextCursor sel = chosen;
    const QTextDocument* doc = sel.document();
    const QTextBlock first = doc->findBlock(sel.selectionStart());
    QTextBlock last = doc->findBlock(sel.selectionEnd());

    if (last != first && sel.selectionEnd() == last.position())
    {
        last = last.previous(); // nothing of that line is selected
    }

    sel.beginEditBlock();

    for (QTextBlock b = first; b.isValid(); b = b.next())
    {
        QTextCursor cursor(b);

        change(cursor);

        if (b == last)
        {
            break;
        }
    }

    sel.endEditBlock();
}

void ScriptEditing::indent(const QTextCursor& chosen, const Indent& by)
{
    const auto change = [&by](QTextCursor& c)
    {
        if (!c.block().text().isEmpty())
        {
            c.insertText(by.text());
        }
    };

    forLines(chosen, change);
}

void ScriptEditing::unindent(const QTextCursor& chosen, const Indent& by)
{
    const auto change = [&by](QTextCursor& c)
    {
        const QString text = c.block().text();
        int n = 0;

        if (text.startsWith(u'\t'))
        {
            n = 1;
        }
        else
        {
            while (n < by.width && n < text.size() && text[n] == u' ')
            {
                ++n;
            }
        }

        c.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor, n);
        c.removeSelectedText();
    };

    forLines(chosen, change);
}

void ScriptEditing::tab(QTextCursor& c, const Indent& by)
{
    if (c.hasSelection())
    {
        return indent(c, by);
    }

    c.insertText(by.tabs ? by.text() : QString(by.width - c.positionInBlock() % by.width, u' '));
}

void ScriptEditing::toggleComment(const QTextCursor& chosen, const CodeLanguage* language)
{
    const QString mark = language ? language->lineComment() : QString();

    if (mark.isEmpty())
    {
        return;
    }

    bool all = true;
    bool any = false;

    const auto starts = [&mark](const QString& t)
    {
        return t.trimmed().startsWith(mark, Qt::CaseInsensitive);
    };

    const auto change = [&](QTextCursor& c)
    {
        const QString text = c.block().text();
        if (!text.trimmed().isEmpty())
        {
            any = true;
            all = all && starts(text);
        }
    };

    forLines(chosen, change);

    if (!any)
    {
        return;
    }

    const auto toggleComment = [&](QTextCursor& c)
    {
        const QString text = c.block().text();

        if (text.trimmed().isEmpty())
        {
            return;
        }

        qsizetype at = 0;

        while (text[at].isSpace())
        {
            ++at;
        }

        c.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, int(at));

        if (!all)
        {
            c.insertText(mark + u' ');
            return;
        }

        const bool space = text.mid(at + mark.size(), 1) == QLatin1String(" ");

        c.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor, int(mark.size()) + (space ? 1 : 0));
        c.removeSelectedText();
    };

    forLines(chosen, toggleComment);
}

void ScriptEditing::newLine(QTextCursor& c)
{
    const QString before = c.block().text().left(c.positionInBlock());
    qsizetype n = 0;

    while (n < before.size() && (before[n] == u' ' || before[n] == u'\t'))
    {
        ++n;
    }

    c.insertText(QLatin1String("\n") + before.left(n));
}

QChar ScriptEditing::partner(QChar c, int* direction)
{
    static const QString open = QStringLiteral("([{");
    static const QString close = QStringLiteral(")]}");

    if (const qsizetype i = open.indexOf(c); i >= 0)
    {
        *direction = 1;

        return close[i];
    }

    if (const qsizetype i = close.indexOf(c); i >= 0)
    {
        *direction = -1;

        return open[i];
    }

    return {};
}

bool ScriptEditing::isCode(const QTextBlock& line, int column)
{
    const auto* data = static_cast<ScriptLineData*>(line.userData());
    const ScriptToken token = data ? data->at(column) : ScriptToken::Plain;

    return token != ScriptToken::String && token != ScriptToken::Comment;
}

// Brackets in strings and comments match nothing. The whole script is at most a few hundred kilobytes, read once.
int ScriptEditing::matchingBracket(const QTextDocument& doc, int position)
{
    QTextBlock block = doc.findBlock(position);
    int at = position - block.position();

    if (!block.isValid() || at >= block.length() - 1)
    {
        return -1;
    }

    BracketSearch search;
    search.own = block.text().at(at);
    search.other = partner(search.own, &search.direction);

    if (search.other.isNull() || !isCode(block, at))
    {
        return -1;
    }

    while (block.isValid())
    {
        const int column = matchInLine(block, at, &search);
        if (column >= 0)
        {
            return block.position() + column;
        }

        block = search.direction > 0 ? block.next() : block.previous();
        at = search.direction > 0 ? 0 : int(block.text().size()) - 1;
    }

    return -1;
}

int ScriptEditing::matchInLine(const QTextBlock& line, int from, BracketSearch* search)
{
    const QString text = line.text();
    for (int at = from; at >= 0 && at < text.size(); at += search->direction)
    {
        if ((text[at] != search->own && text[at] != search->other) || !isCode(line, at))
        {
            continue;
        }

        search->depth += text[at] == search->own ? 1 : -1;

        if (search->depth == 0)
        {
            return at;
        }
    }

    return -1;
}

// The bracket before the cursor, else the one after it.
std::pair<int, int> ScriptEditing::bracketsAt(const QTextDocument& doc, int cursor)
{
    for (const int at : { cursor - 1, cursor })
    {
        const int match = at < 0 ? -1 : matchingBracket(doc, at);
        if (match >= 0)
        {
            return { at, match };
        }
    }

    return { -1, -1 };
}

QTextCursor ScriptEditing::find(const QTextDocument& doc, QTextCursor from, const QString& what, bool backwards,
                                bool matchCase, bool fromHere)
{
    if (what.isEmpty())
    {
        return {};
    }

    QTextDocument::FindFlags flags;

    if (backwards)
    {
        flags |= QTextDocument::FindBackward;
    }

    if (matchCase)
    {
        flags |= QTextDocument::FindCaseSensitively;
    }

    if (fromHere)
    {
        from.setPosition(from.selectionStart()); // while typing, the place found so far still counts
    }

    const QTextCursor hit = doc.find(what, from, flags);

    return hit.isNull() ? doc.find(what, backwards ? doc.characterCount() - 1 : 0, flags) : hit;
}

int ScriptEditing::count(const QTextDocument& doc, const QString& what, bool matchCase)
{
    int n = 0;

    const auto flags = matchCase ? QTextDocument::FindCaseSensitively : QTextDocument::FindFlags();
    for (QTextCursor c = doc.find(what, 0, flags); !what.isEmpty() && !c.isNull(); c = doc.find(what, c, flags))
    {
        ++n;
    }

    return n;
}

int ScriptEditing::replaceAll(QTextCursor edit, const QString& what, const QString& with, bool matchCase)
{
    int n = 0;
    const auto flags = matchCase ? QTextDocument::FindCaseSensitively : QTextDocument::FindFlags();
    const QTextDocument* doc = edit.document();

    edit.beginEditBlock(); // one step to undo

    for (QTextCursor c = doc->find(what, 0, flags); !what.isEmpty() && !c.isNull(); c = doc->find(what, c, flags))
    {
        c.insertText(with);
        ++n;
    }

    edit.endEditBlock();
    return n;
}

} // namespace updraft::code_edit
