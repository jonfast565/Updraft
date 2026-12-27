// +--------------------------------------------------------------------------------------------------+
// | File:        IconGenerator.h                                                                     |
// | Description: Draws the icon files of the apps from their marks: an iconset for macOS, PNG files  |
// |              for Linux, an .ico for Windows.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QString>
#include <QStringList>

// Draws the icon files of the apps from their marks: an iconset for macOS, PNG files for Linux, an .ico for Windows.
class IconGenerator
{
public:
    static int run(const QStringList& args);

private:
    using Mark = QPixmap (*)(int size, qreal scale);

    explicit IconGenerator(Mark mark)
        : m_mark(mark)
    {}

    static Mark takeMark(QStringList* args);
    static bool writePreview(const QString& file);
    static void drawPreviewHalf(QPainter* painter, int left, const QColor& ink);
    static int usage();
    QImage render(int size, qreal scale, bool margin) const;
    bool writePngs(const QString& folder) const;
    bool writeIco(const QString& file) const;
    bool writeIconset(const QString& folder) const;

    Mark m_mark;
};
