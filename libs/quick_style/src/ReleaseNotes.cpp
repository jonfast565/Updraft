#include "updraft/quick_style/ReleaseNotes.h"

#include "NotesStyle.h"
#include "updraft/quick_style/Theme.h"

#include <QDesktopServices>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>

namespace updraft::quick_style
{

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
