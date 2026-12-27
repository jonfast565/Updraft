// updraft-icongen [--fleet|--packager|--ide] <dir.iconset>   write the app icon sizes iconutil expects (--png-dir / --ico: Linux and Windows sets)
// updraft-icongen --preview <file.png>   a contact sheet of the glyphs, brand and installer marks (light and dark)
#include "updraft/ui_style/Icons.h"

#include <QBuffer>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QPainter>
#include <functional>

using namespace updraft::ui_style;

// A Windows .ico: a directory of PNG-compressed images (supported since Vista), one per size.
class IcoWriter
{
public:
    static bool write(const QString& path, const std::function<QImage(int)>& render)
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
            ds << dim << dim << quint8(0) << quint8(0) << quint16(1) << quint16(32) << quint32(pngs[i].size())
               << offset;
            offset += quint32(pngs[i].size());
        }

        for (const QByteArray& png : pngs)
        {
            out.append(png);
        }

        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(out) == out.size();
    }
};

int main(int argc, char** argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen"); // runs during the build: no display needed
    QGuiApplication app(argc, argv);
    const QStringList args = app.arguments().mid(1);

    if (args.size() == 2 && args[0] == u"--preview")
    {
        QImage sheet(1100, 420, QImage::Format_ARGB32);
        sheet.fill(Qt::transparent);
        QPainter p(&sheet);
        p.fillRect(0, 0, 550, 420, QColor(0xf5, 0xf5, 0xf7));
        p.fillRect(550, 0, 550, 420, QColor(0x1e, 0x1e, 0x20));

        for (int half = 0; half < 2; ++half)
        {
            const QColor ink = half ? QColor(0xe5, 0xe5, 0xe7) : QColor(0x1f, 0x29, 0x37);
            for (int g = 0; g <= int(Glyph::Computer); ++g)
            {
                const int x = half * 550 + 20 + (g % 8) * 64, y = 20 + (g / 8) * 64;
                p.drawPixmap(x, y, glyphPixmap(Glyph(g), 32, ink));
                p.drawPixmap(x + 38, y + 8, glyphPixmap(Glyph(g), 16, ink));
            }

            p.drawPixmap(half * 550 + 20, 220, brandMark(128));
            p.drawPixmap(half * 550 + 160, 220, brandMark(32));
            p.drawPixmap(half * 550 + 200, 220, brandMark(16));
            p.drawPixmap(half * 550 + 160, 270, installerMark(32));
            p.drawPixmap(half * 550 + 200, 270, installerMark(16));
        }

        p.end();
        return sheet.save(args[1]) ? 0 : 1;
    }

    // updraft-icongen [--fleet|--packager|--ide] <dir.iconset> | --png-dir <dir> | --ico <file.ico>
    const bool fleet = args.contains(u"--fleet"), packager = args.contains(u"--packager"),
               ide = args.contains(u"--ide");
    QStringList rest = args;
    rest.removeAll(QStringLiteral("--fleet"));
    rest.removeAll(QStringLiteral("--packager"));
    rest.removeAll(QStringLiteral("--ide"));
    const auto mark = [fleet, packager, ide](int px)
    {
        return ide ? ideMark(px) : packager ? packagerMark(px) : fleet ? fleetMark(px) : brandMark(px);
    };

    // macOS app icons keep a margin around the tile (824 of 1024 px); tiny sizes use the whole canvas to stay legible
    const auto render = [&](int s, qreal dpr, bool margin)
    {
        const int px = int(s * dpr);
        QImage img(px, px, QImage::Format_ARGB32);
        img.fill(Qt::transparent);
        const int tile = margin && s >= 128 ? int(px * 824.0 / 1024.0) : px;
        QPainter p(&img);
        p.drawPixmap((px - tile) / 2, (px - tile) / 2, mark(tile));
        return img;
    };

    if (rest.size() == 2 && rest[0] == u"--png-dir")
    { // Linux hicolor sizes
        QDir().mkpath(rest[1]);

        for (int s : { 16, 24, 32, 48, 64, 128, 256, 512 })
        {
            if (!render(s, 1.0, false).save(QStringLiteral("%1/%2x%2.png").arg(rest[1]).arg(s)))
            {
                return 1;
            }
        }

        return 0;
    }

    if (rest.size() == 2 && rest[0] == u"--ico")
    {
        return IcoWriter::write(rest[1],
                                [&](int s)
                                {
                                    return render(s, 1.0, false);
                                })
                   ? 0
                   : 1;
    }

    if (rest.size() != 1)
    {
        fprintf(
            stderr,
            "usage: updraft-icongen [--fleet|--packager|--ide] <dir.iconset> | --png-dir <dir> | --ico <file>\n       updraft-icongen --preview <file.png>\n");
        return 2;
    }

    QDir().mkpath(rest[0]);

    for (int s : { 16, 32, 128, 256, 512 })
    {
        if (!render(s, 1.0, true).save(QStringLiteral("%1/icon_%2x%2.png").arg(rest[0]).arg(s)))
        {
            return 1;
        }

        if (!render(s, 2.0, true).save(QStringLiteral("%1/icon_%2x%2@2x.png").arg(rest[0]).arg(s)))
        {
            return 1;
        }
    }

    return 0;
}
