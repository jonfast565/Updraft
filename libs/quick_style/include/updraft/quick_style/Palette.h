// +--------------------------------------------------------------------------------------------------+
// | File:        Palette.h                                                                           |
// | Description: The colours of one mode, made from its main colour and its gray.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Export.h"

#include <QColor>
#include <QList>
#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace updraft::quick_style
{

// The colours of one mode, made from its main colour and its gray. The other colours take their hue and stay as light
// as they were designed, so what could be read can still be read; a choice too close to the page is moved until it can.
class UPDRAFT_QUICK_STYLE_EXPORT Palette
{
    Q_GADGET
    QML_VALUE_TYPE(shades)
    Q_PROPERTY(QColor ground MEMBER ground FINAL)
    Q_PROPERTY(QColor page MEMBER page FINAL)
    Q_PROPERTY(QColor raised MEMBER raised FINAL)
    Q_PROPERTY(QColor line MEMBER line FINAL)
    Q_PROPERTY(QColor edge MEMBER edge FINAL)
    Q_PROPERTY(QColor selected MEMBER selected FINAL)
    Q_PROPERTY(QColor ink MEMBER ink FINAL)
    Q_PROPERTY(QColor muted MEMBER muted FINAL)
    Q_PROPERTY(QColor accent MEMBER accent FINAL)
    Q_PROPERTY(QColor onAccent MEMBER onAccent FINAL)
public:
    Palette()
        : Palette(false)
    {}

    explicit Palette(bool dark, const QColor& main = {}, const QColor& gray = {}); // invalid: the standard one

    static QColor standardMain(bool dark) { return QColor(dark ? 0x8db4ff : 0x2356d8); }

    static QColor standardGray(bool dark) { return QColor(dark ? 0xa3b2cb : 0x4c5c74); }

    static double luminance(const QColor& c);
    static double contrast(const QColor& a, const QColor& b);
    static constexpr double kReadable = 4.5; // WCAG AA for text
    bool operator==(const Palette&) const = default;

    QColor ground;
    QColor page;
    QColor raised;
    QColor line;
    QColor edge;
    QColor selected;
    QColor ink;
    QColor muted;
    QColor accent;
    QColor onAccent;
    // behind a neutral word, and behind one in the main colour
    QColor quiet;
    QColor soft;

private:
    static QColor withLuminance(const QColor& hue, double saturation, double luminance);
    static QColor tinted(const QColor& designed, const QColor& standard, const QColor& chosen);
    static QColor pale(const QColor& designed, const QColor& standard, const QColor& chosen);
    static QColor readable(const QColor& c, const QColor& on, bool dark);
};

} // namespace updraft::quick_style
