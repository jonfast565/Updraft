#include "updraft/quick_style/Theme.h"

#include "updraft/quick_style/Motion.h"

#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlEngine>
#include <QStyleHints>

namespace updraft::quick_style {

Theme::Theme(QObject *parent) : QObject(parent)
{
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &Theme::follow);
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, &Theme::follow);   // less movement may have been asked for meanwhile
    follow();
}

Theme *Theme::instance()
{
    static Theme *theme = new Theme(qGuiApp);
    return theme;
}

Theme *Theme::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(instance(), QJSEngine::CppOwnership);   // engines come and go
    return instance();
}

void Theme::force(std::optional<bool> dark)
{
    m_forced = dark;
    follow();
}

void Theme::follow()
{
    const bool dark = m_forced.value_or(QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark), still = Motion::reduced();
    if (dark == m_dark && still == m_still) return;
    m_dark = dark;
    m_still = still;
    emit changed();
}

QColor Theme::hover() const
{
    QColor c = ink();
    c.setAlphaF(m_dark ? 0.08f : 0.06f);
    return c;
}

// In the order of ui_style::Tone: none, neutral, accent, success, warning, danger.
QList<QColor> Theme::tones() const
{
    return {ink(), muted(), accent(), pick(0x0b6b4b, 0x5fd6a5), pick(0x8f4a00, 0xf5be62), pick(0xb1283a, 0xff9aa5)};
}

QList<QColor> Theme::tints() const
{
    return {page(), pick(0xe6ecf4, 0x2b3955), pick(0xdce8fd, 0x2a4070), pick(0xd8f2e6, 0x1d4540), pick(0xfdebd0, 0x4a3b2a), pick(0xfde0e3, 0x4f2c3d)};
}

// Of a tile: its frame and its letter, on a page.
QList<QColor> Theme::hues() const
{
    return {pick(0x2356d8, 0x8db4ff), pick(0x0b7285, 0x66d0e0), pick(0x7048c6, 0xbda4ff), pick(0xb0413e, 0xff9f9a), pick(0x2b7a3d, 0x7bd58c), pick(0x9c5a00, 0xf0b35c)};
}

int Theme::hueOf(const QString &name)
{
    uint sum = 7;   // not qHash: that differs from run to run
    for (const QChar c : name) sum = sum * 31 + c.unicode();
    return int(sum % kHues);
}

QString Theme::mono() { return QFontDatabase::systemFont(QFontDatabase::FixedFont).family(); }

} // namespace updraft::quick_style
