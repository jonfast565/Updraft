#include "updraft/quick_style/ReleaseNotes.h"

#include "updraft/quick_style/Theme.h"

#include <QDesktopServices>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>

namespace updraft::quick_style
{

namespace
{

// Smaller headings than Markdown's, air between the paragraphs, lists close to the edge, and links in our colour.
class NotesStyle
{
public:
    static void apply(QTextDocument& doc, const QColor& link)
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

private:
    static void space(const QTextBlock& b, bool heading)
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

    static void style(QTextDocument& doc, const QTextFragment& part, bool heading, const QColor& link)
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
};

} // namespace

// A picture is replaced by its description, so none can track.
QString ReleaseNotes::html(const QString& markdown, const QColor& link)
{
    static const QRegularExpression image(QStringLiteral(R"(!\[([^\]]*)\](\([^)]*\)|\[[^\]]*\])?)"));

    if (markdown.trimmed().isEmpty())
    {
        return {};
    }

    QTextDocument doc;
    QFont font = QGuiApplication::font();
    font.setPixelSize(Theme::body());
    doc.setDefaultFont(font);
    doc.setMarkdown(QString(markdown).replace(image, QStringLiteral("\\1")),
                    QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub) |
                        QTextDocument::MarkdownNoHTML);
    NotesStyle::apply(doc, link);
    static const QRegularExpression anyImage(QStringLiteral("<img[^>]*>"));
    return doc.toHtml().remove(anyImage);
}

std::function<void(const QUrl&)>& ReleaseNotes::opener()
{
    static std::function<void(const QUrl&)> open = [](const QUrl& u)
    {
        QDesktopServices::openUrl(u);
    };

    return open;
}

void ReleaseNotes::open(const QUrl& link)
{
    static const QStringList safe{ QStringLiteral("http"), QStringLiteral("https"), QStringLiteral("mailto") };
    if (safe.contains(link.scheme().toLower()))
    {
        opener()(link);
    }
}

} // namespace updraft::quick_style
