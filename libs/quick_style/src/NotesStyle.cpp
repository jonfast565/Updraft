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
    QTextCursor cursor(b);
    QTextBlockFormat format;

    format.setTopMargin(heading && b.blockNumber() > 0 ? 10 : 0);
    format.setBottomMargin(heading || b.textList() ? 4 : 10);

    if (b.textList())
    {
        format.setLeftMargin(16 * b.textList()->format().indent());

        QTextListFormat list = b.textList()->format();
        if (list.indent() > 0 && b.textList()->itemNumber(b) == b.textList()->count() - 1)
        {
            list.setIndent(0);
            cursor.mergeBlockFormat(format);
            b.textList()->setFormat(list);
            return;
        }
    }

    cursor.mergeBlockFormat(format);
}

void NotesStyle::style(QTextDocument& doc, const QTextFragment& part, bool heading, const QColor& link)
{
    QTextCharFormat format;

    if (heading)
    {
        format.setProperty(QTextFormat::FontPixelSize, Theme::lead());
    }

    if (heading)
    {
        format.setProperty(QTextFormat::FontSizeAdjustment, 0);
    }

    if (part.charFormat().isAnchor())
    {
        format.setForeground(link);
    }

    QTextCursor cursor(&doc);

    cursor.setPosition(part.position());
    cursor.setPosition(part.position() + part.length(), QTextCursor::KeepAnchor);
    cursor.mergeCharFormat(format);
}

} // namespace updraft::quick_style
