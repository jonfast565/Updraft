// +--------------------------------------------------------------------------------------------------+
// | File:        NotesStyle.h                                                                        |
// | Description: Smaller headings than Markdown's, air between the paragraphs, lists close to the    |
// |              edge, and links in our colour.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QDesktopServices>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>
#include <QColor>
#include <QtQml/qqmlregistration.h>

namespace updraft::quick_style
{

// Smaller headings than Markdown's, air between the paragraphs, lists close to the edge, and links in our colour.
class NotesStyle
{
public:
    static void apply(QTextDocument& doc, const QColor& link);

private:
    static void space(const QTextBlock& b, bool heading);

    static void style(QTextDocument& doc, const QTextFragment& part, bool heading, const QColor& link);
};

} // namespace updraft::quick_style
