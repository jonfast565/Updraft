#include "updraft/fleet_ui/DiskPie.h"
#include "updraft/ui_style/Theme.h"

#include <QLocale>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace updraft::fleet_ui {

DiskPie::DiskPie(QWidget *parent) : QWidget(parent)
{
    setAccessibleName(QStringLiteral("Disk space"));
    setAccessibleDescription(summary());
}

QString DiskPie::gb(double v) { return QLocale().toString(v, 'f', 1) + QStringLiteral(" GB"); }

QString DiskPie::summary() const
{
    if (!known()) return QStringLiteral("Disk: no figures yet");
    return QStringLiteral("Disk: %1 used of %2 (%3%), %4 free").arg(gb(m_used), gb(m_total)).arg(int(std::lround(usedFraction() * 100))).arg(gb(m_total - m_used));
}

void DiskPie::setUsage(double usedGb, double totalGb)
{
    m_used = usedGb;
    m_total = totalGb;
    setAccessibleDescription(summary());
    update();
}

void DiskPie::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const int side = std::min(width(), height()) - 6;
    const QRectF box((width() - side) / 2.0, (height() - side) / 2.0, side, side);
    const QColor free = ui_style::mix(palette().color(QPalette::Window), palette().color(QPalette::WindowText), 0.16);
    if (!known()) {
        p.setPen(QPen(ui_style::hairline(palette()), 1.5, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(box);
        return;
    }
    const double used = usedFraction();
    const QColor usedColor = ui_style::toneColor(used >= 0.9 ? ui_style::Tone::Warning : ui_style::Tone::Accent, palette());
    p.setPen(Qt::NoPen);
    p.setBrush(free);
    p.drawEllipse(box);
    p.setBrush(usedColor);
    if (used >= 0.9999) p.drawEllipse(box);
    else p.drawPie(box, 90 * 16, -int(std::lround(used * 360 * 16)));   // clockwise from twelve o'clock
    p.setPen(QPen(palette().color(QPalette::Window), 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(box);
}

} // namespace updraft::fleet_ui
