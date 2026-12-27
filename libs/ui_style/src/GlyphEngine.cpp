#include "GlyphEngine.h"

#include "updraft/ui_style/Theme.h"

#include <QApplication>
#include <QIconEngine>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QTransform>

#include <cmath>

namespace updraft::ui_style
{

QColor GlyphEngine::colorFor(QIcon::Mode mode) const
{
    const QPalette pal = QApplication::palette();
    QColor c = m_color.isValid() ? m_color : pal.color(QPalette::WindowText);

    if (mode == QIcon::Disabled)
    {
        c.setAlphaF(0.35);
    }
    else if (mode == QIcon::Selected && !m_color.isValid())
    {
        c = pal.color(QPalette::HighlightedText);
    }

    return c;
}

} // namespace updraft::ui_style
