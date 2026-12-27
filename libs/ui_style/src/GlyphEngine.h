// +--------------------------------------------------------------------------------------------------+
// | File:        GlyphEngine.h                                                                       |
// | Description: A Qt icon engine that paints one of Updraft's glyphs sharply at any size in a       |
// |              colour that follows the mode.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Shape.h"
#include "updraft/ui_style/Icons.h"

#include <QApplication>
#include <QIconEngine>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QString>
#include <QTransform>

#include <algorithm>
#include <cmath>

namespace updraft::ui_style
{

class GlyphEngine : public QIconEngine
{
public:
    GlyphEngine(Glyph g, QColor c)
        : m_g(g),
          m_color(c)
    {}

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State) override
    {
        Shape::paintGlyph(*painter, m_g, rect, colorFor(mode));
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1.0);
    }

    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State, qreal scale) override
    {
        return glyphPixmap(m_g, std::min(size.width(), size.height()), colorFor(mode), scale);
    }

    QIconEngine* clone() const override { return new GlyphEngine(m_g, m_color); }

    QString key() const override { return QStringLiteral("updraft-glyph"); }

private:
    QColor colorFor(QIcon::Mode mode) const;

    Glyph m_g;
    QColor m_color;
};

} // namespace updraft::ui_style
