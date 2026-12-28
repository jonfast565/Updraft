#include "IcoWriter.h"

#include <QBuffer>
#include <QByteArray>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QList>
#include <QPainter>
#include <QString>

#include <functional>

bool IcoWriter::write(const QString& path, const std::function<QImage(int)>& render)
{
    const QList<int> sizes{ 16, 24, 32, 48, 64, 128, 256 };
    QList<QByteArray> pngs;

    for (int s : sizes)
    {
        QByteArray png;
        QBuffer buf(&png);

        buf.open(QIODevice::WriteOnly);

        if (!render(s).save(&buf, "PNG"))
        {
            return false;
        }

        pngs << png;
    }

    QByteArray out;
    QDataStream ds(&out, QIODevice::WriteOnly);

    ds.setByteOrder(QDataStream::LittleEndian);
    ds << quint16(0) << quint16(1) << quint16(sizes.size());

    quint32 offset = 6 + 16 * sizes.size();
    for (int i = 0; i < sizes.size(); ++i)
    {
        const quint8 dim = sizes[i] >= 256 ? 0 : quint8(sizes[i]); // 0 means 256

        ds << dim << dim << quint8(0) << quint8(0) << quint16(1) << quint16(32) << quint32(pngs[i].size()) << offset;
        offset += quint32(pngs[i].size());
    }

    for (const QByteArray& png : pngs)
    {
        out.append(png);
    }

    QFile file(path);

    return file.open(QIODevice::WriteOnly) && file.write(out) == out.size();
}
