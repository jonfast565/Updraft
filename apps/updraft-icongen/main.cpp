// updraft-icongen <dir.iconset>          write the app icon sizes iconutil expects
// updraft-icongen --preview <file.png>   a contact sheet of the glyphs, brand mark and wizard art (light and dark)
#include "updraft/ui_style/Icons.h"

#include <QDir>
#include <QGuiApplication>
#include <QPainter>

using namespace updraft::ui_style;

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");   // runs during the build: no display needed
    QGuiApplication app(argc, argv);
    const QStringList args = app.arguments().mid(1);
    if (args.size() == 2 && args[0] == u"--preview") {
        QImage sheet(1100, 420, QImage::Format_ARGB32);
        sheet.fill(Qt::transparent);
        QPainter p(&sheet);
        p.fillRect(0, 0, 550, 420, QColor(0xf5, 0xf5, 0xf7));
        p.fillRect(550, 0, 550, 420, QColor(0x1e, 0x1e, 0x20));
        for (int half = 0; half < 2; ++half) {
            const QColor ink = half ? QColor(0xe5, 0xe5, 0xe7) : QColor(0x1f, 0x29, 0x37);
            for (int g = 0; g <= int(Glyph::Computer); ++g) {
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
        p.drawPixmap(780, 200, wizardWatermark({100, 200}, 0));
        p.drawPixmap(890, 200, wizardWatermark({100, 200}, 1));
        p.drawPixmap(1000, 200, wizardWatermark({90, 200}, 2));
        p.end();
        return sheet.save(args[1]) ? 0 : 1;
    }
    if (args.size() != 1) { fprintf(stderr, "usage: updraft-icongen <dir.iconset> | --preview <file.png>\n"); return 2; }
    QDir().mkpath(args[0]);
    // macOS app icons keep a margin around the tile (824 of 1024 px); tiny sizes use the whole canvas to stay legible
    const auto render = [](int s, qreal dpr) {
        const int px = int(s * dpr);
        QImage img(px, px, QImage::Format_ARGB32);
        img.fill(Qt::transparent);
        const int tile = s >= 128 ? int(px * 824.0 / 1024.0) : px;
        QPainter p(&img);
        p.drawPixmap((px - tile) / 2, (px - tile) / 2, brandMark(tile));
        return img;
    };
    for (int s : {16, 32, 128, 256, 512}) {
        if (!render(s, 1.0).save(QStringLiteral("%1/icon_%2x%2.png").arg(args[0]).arg(s))) return 1;
        if (!render(s, 2.0).save(QStringLiteral("%1/icon_%2x%2@2x.png").arg(args[0]).arg(s))) return 1;
    }
    return 0;
}
