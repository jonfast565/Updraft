#include "IconGenerator.h"

#include "IcoWriter.h"
#include "updraft/ui_style/Icons.h"

#include <QColor>
#include <QDir>

#include <cstdio>

using namespace updraft::ui_style;

int IconGenerator::run(const QStringList& args)
{
    if (args.size() == 2 && args[0] == u"--preview")
    {
        return writePreview(args[1]) ? 0 : 1;
    }

    QStringList rest = args;
    const IconGenerator icons(takeMark(&rest));

    if (rest.size() == 2 && rest[0] == u"--png-dir")
    {
        return icons.writePngs(rest[1]) ? 0 : 1;
    }

    if (rest.size() == 2 && rest[0] == u"--ico")
    {
        return icons.writeIco(rest[1]) ? 0 : 1;
    }

    if (rest.size() != 1)
    {
        return usage();
    }

    return icons.writeIconset(rest[0]) ? 0 : 1;
}

// The app's mark that the options name; they are taken out of the arguments
IconGenerator::Mark IconGenerator::takeMark(QStringList* args)
{
    const bool fleet = args->removeAll(QStringLiteral("--fleet")) > 0;
    const bool packager = args->removeAll(QStringLiteral("--packager")) > 0;
    const bool ide = args->removeAll(QStringLiteral("--ide")) > 0;

    return ide ? &ideMark : packager ? &packagerMark : fleet ? &fleetMark : &brandMark;
}

bool IconGenerator::writePreview(const QString& file)
{
    QImage sheet(1100, 420, QImage::Format_ARGB32);

    sheet.fill(Qt::transparent);

    QPainter painter(&sheet);

    painter.fillRect(0, 0, 550, 420, QColor(0xf5, 0xf5, 0xf7));
    painter.fillRect(550, 0, 550, 420, QColor(0x1e, 0x1e, 0x20));
    drawPreviewHalf(&painter, 0, QColor(0x1f, 0x29, 0x37));
    drawPreviewHalf(&painter, 550, QColor(0xe5, 0xe5, 0xe7));
    painter.end();
    return sheet.save(file);
}

void IconGenerator::drawPreviewHalf(QPainter* painter, int left, const QColor& ink)
{
    for (int glyph = 0; glyph <= int(Glyph::Computer); ++glyph)
    {
        const int x = left + 20 + (glyph % 8) * 64;
        const int y = 20 + (glyph / 8) * 64;

        painter->drawPixmap(x, y, glyphPixmap(Glyph(glyph), 32, ink));
        painter->drawPixmap(x + 38, y + 8, glyphPixmap(Glyph(glyph), 16, ink));
    }

    painter->drawPixmap(left + 20, 220, brandMark(128));
    painter->drawPixmap(left + 160, 220, brandMark(32));
    painter->drawPixmap(left + 200, 220, brandMark(16));
    painter->drawPixmap(left + 160, 270, installerMark(32));
    painter->drawPixmap(left + 200, 270, installerMark(16));
}

int IconGenerator::usage()
{
    std::fprintf(
        stderr,
        "usage: updraft-icongen [--fleet|--packager|--ide] <dir.iconset> | --png-dir <dir> | --ico <file>\n       updraft-icongen --preview <file.png>\n");
    return 2;
}

// macOS app icons keep a margin around the tile (824 of 1024 px); tiny sizes use the whole canvas to stay legible
QImage IconGenerator::render(int size, qreal scale, bool margin) const
{
    const int pixels = int(size * scale);
    QImage image(pixels, pixels, QImage::Format_ARGB32);

    image.fill(Qt::transparent);

    const int tile = margin && size >= 128 ? int(pixels * 824.0 / 1024.0) : pixels;
    QPainter painter(&image);

    painter.drawPixmap((pixels - tile) / 2, (pixels - tile) / 2, m_mark(tile, 1.0));
    return image;
}

// Linux: the sizes of the hicolor theme
bool IconGenerator::writePngs(const QString& folder) const
{
    QDir().mkpath(folder);

    for (const int size : { 16, 24, 32, 48, 64, 128, 256, 512 })
    {
        if (!render(size, 1.0, false).save(QStringLiteral("%1/%2x%2.png").arg(folder).arg(size)))
        {
            return false;
        }
    }

    return true;
}

bool IconGenerator::writeIco(const QString& file) const
{
    const auto draw = [this](int size)
    {
        return render(size, 1.0, false);
    };

    return IcoWriter::write(file, draw);
}

bool IconGenerator::writeIconset(const QString& folder) const
{
    QDir().mkpath(folder);

    for (const int size : { 16, 32, 128, 256, 512 })
    {
        const QString name = QStringLiteral("%1/icon_%2x%2").arg(folder).arg(size);
        if (!render(size, 1.0, true).save(name + QStringLiteral(".png")) ||
            !render(size, 2.0, true).save(name + QStringLiteral("@2x.png")))
        {
            return false;
        }
    }

    return true;
}
