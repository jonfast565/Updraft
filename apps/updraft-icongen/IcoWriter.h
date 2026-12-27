// +--------------------------------------------------------------------------------------------------+
// | File:        IcoWriter.h                                                                         |
// | Description: A Windows .ico: a directory of PNG-compressed images (supported since Vista), one   |
// |              per size.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QBuffer>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QString>

#include <functional>

// A Windows .ico: a directory of PNG-compressed images (supported since Vista), one per size.
class IcoWriter
{
public:
    static bool write(const QString& path, const std::function<QImage(int)>& render);
};
