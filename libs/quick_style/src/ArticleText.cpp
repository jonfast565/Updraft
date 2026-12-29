#include "updraft/quick_style/ArticleText.h"

#include "NotesStyle.h"
#include "updraft/quick_style/Theme.h"

#include <QGuiApplication>
#include <QImageReader>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

namespace updraft::quick_style
{

// The parts of an article stand out from the questions in them.
void ArticleText::enlargeParts(QTextDocument& doc)
{
    for (QTextBlock b = doc.begin(); b.isValid(); b = b.next())
    {
        if (b.blockFormat().headingLevel() != 2)
        {
            continue;
        }

        QTextCursor cursor(b);
        QTextCharFormat format;

        format.setProperty(QTextFormat::FontPixelSize, Theme::title());
        cursor.select(QTextCursor::BlockUnderCursor);
        cursor.mergeCharFormat(format);
    }
}

QString ArticleText::html(const QString& markdown, const QColor& link, int width)
{
    static const QRegularExpression image(QStringLiteral("<img[^>]*src=\"([^\"]*)\"[^>]*>"));
    static const QRegularExpression ours(QStringLiteral("^pictures/([a-z0-9-]+\\.png)$"));
    QTextDocument doc;
    QFont font = QGuiApplication::font();

    font.setPixelSize(Theme::body());
    doc.setDefaultFont(font);
    doc.setMarkdown(markdown, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub) |
                                  QTextDocument::MarkdownNoHTML);
    NotesStyle::apply(doc, link);
    enlargeParts(doc);

    QString html = doc.toHtml();

    for (auto found = image.match(html); found.hasMatch(); found = image.match(html, found.capturedStart() + 1))
    {
        const auto name = ours.match(found.captured(1));
        const QString file = QLatin1String(kPictures) + name.captured(1);
        const QSize size = name.hasMatch() ? QImageReader(u':' + file).size() : QSize();
        const QString shown =
            size.isEmpty()
                ? QString()
                : QStringLiteral("<img src=\"qrc:%1\" width=\"%2\">").arg(file).arg(qMin(width, size.width()));

        html.replace(found.capturedStart(), found.capturedLength(), shown);
    }

    return html;
}

} // namespace updraft::quick_style
