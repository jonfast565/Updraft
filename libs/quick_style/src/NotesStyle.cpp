#include "NotesStyle.h"

#include "updraft/quick_style/Theme.h"

#include <QDesktopServices>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>

namespace updraft::quick_style
{

void NotesStyle::apply(QTextDocument& doc, const QColor& link)
{
    for (QTextBlock b = doc.begin(); b.isValid(); b = b.next())
    {
        const bool heading = b.blockFormat().headingLevel() > 0;
        space(b, heading);

        for (auto it = b.begin(); !it.atEnd(); ++it)
        {
            style(doc, it.fragment(), heading, link);
        }
    }
}

void NotesStyle::space(const QTextBlock& b, bool heading)
{
    QTextCursor c(b);
    QTextBlockFormat f;
    f.setTopMargin(heading && b.blockNumber() > 0 ? 10 : 0);
    f.setBottomMargin(heading || b.textList() ? 4 : 10);

    if (b.textList())
    {
        f.setLeftMargin(16 * b.textList()->format().indent());

        QTextListFormat list = b.textList()->format();
        if (list.indent() > 0 && b.textList()->itemNumber(b) == b.textList()->count() - 1)
        {
            list.setIndent(0);
            c.mergeBlockFormat(f);
            b.textList()->setFormat(list);
            return;
        }
    }

    c.mergeBlockFormat(f);
}

void NotesStyle::style(QTextDocument& doc, const QTextFragment& part, bool heading, const QColor& link)
{
    QTextCharFormat f;

    if (heading)
    {
        f.setProperty(QTextFormat::FontPixelSize, Theme::lead());
    }

    if (heading)
    {
        f.setProperty(QTextFormat::FontSizeAdjustment, 0);
    }

    if (part.charFormat().isAnchor())
    {
        f.setForeground(link);
    }

    QTextCursor c(&doc);
    c.setPosition(part.position());
    c.setPosition(part.position() + part.length(), QTextCursor::KeepAnchor);
    c.mergeCharFormat(f);
}

} // namespace updraft::quick_style
