#pragma once
// How a window looks and whether everyone can use it: light and dark mode, contrast, and a name on every control.
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QStyleHints>
#include <algorithm>
#include <cmath>
#include "Snap.h"

namespace updraft::test {

// WCAG contrast, and the contrast of text as it is drawn: the frame's background beside the text against the
// text's most distinct pixel.
struct Contrast {
    static double luminance(const QColor &c)
    {
        const auto lin = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
        return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
    }
    static double ratio(const QColor &a, const QColor &b)
    {
        const double x = luminance(a), y = luminance(b);
        return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
    }
    static double rendered(QWidget *frame, QLabel *text)
    {
        QWidget *top = frame->window();   // the window, so the frame's translucent tint is drawn over what is behind it
        const QImage img = top->grab(QRect(frame->mapTo(top, QPoint(0, 0)), frame->size())).toImage();
        const qreal dpr = img.devicePixelRatio();
        const QColor bg = img.pixelColor(int((frame->width() - 6) * dpr), int(frame->height() / 2 * dpr));
        const QRect r(text->mapTo(frame, QPoint(0, 0)) * dpr, text->size() * dpr);
        double best = 1.0;
        for (int y = r.top(); y <= r.bottom(); ++y)
            for (int x = r.left(); x <= r.right(); ++x) best = std::max(best, ratio(img.pixelColor(x, y), bg));
        return best;
    }
};

// Light and dark mode. On the real platform the native controls have to follow, which a palette alone does not do; the
// offscreen platform has no modes, so there the palette is set.
class Look {
public:
    static QPalette darkPalette()
    {
        QPalette p;
        for (const auto &[role, c] : std::initializer_list<std::pair<QPalette::ColorRole, QColor>>{
                 {QPalette::Window, {0x1e, 0x1e, 0x1e}}, {QPalette::WindowText, {0xef, 0xef, 0xef}}, {QPalette::Base, {0x19, 0x19, 0x19}},
                 {QPalette::Text, {0xef, 0xef, 0xef}}, {QPalette::Button, {0x2a, 0x2a, 0x2a}}, {QPalette::ButtonText, {0xef, 0xef, 0xef}},
                 {QPalette::AlternateBase, {0x22, 0x22, 0x22}}, {QPalette::Highlight, {0x33, 0x8c, 0xed}}, {QPalette::PlaceholderText, {0x9c, 0x9c, 0x9c}}})
            p.setColor(role, c);
        return p;
    }
    static bool offscreen() { return QGuiApplication::platformName() == QLatin1String("offscreen"); }
    static void set(bool dark)
    {
        if (offscreen()) qApp->setPalette(dark ? darkPalette() : QPalette());
        else QGuiApplication::styleHints()->setColorScheme(dark ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
        for (int i = 0; i < 5; ++i) QCoreApplication::processEvents();
    }
    // <name>-light.png and <name>-dark.png; ends in light mode.
    static void snapBoth(QWidget *w, const QString &name)
    {
        if (qEnvironmentVariableIsEmpty("UPDRAFT_SCREENSHOTS")) return;
        for (const bool dark : {true, false}) {
            set(dark);
            snap(w, name + (dark ? QStringLiteral("-dark") : QStringLiteral("-light")));
        }
    }
    // The controls a screen reader could not name, "" when there are none.
    static QString unnamed(QWidget *w)
    {
        QStringList out;
        for (QWidget *c : w->findChildren<QWidget *>())
            if (c->isVisibleTo(w) && needsName(c) && nameOf(c).trimmed().isEmpty()) out << QString::fromLatin1(c->metaObject()->className());
        return out.join(QStringLiteral(", "));
    }

private:
    static bool needsName(QWidget *c)
    {
        if (qobject_cast<QHeaderView *>(c) || c->objectName().startsWith(QLatin1String("qt_"))) return false;
        if (qobject_cast<QAbstractSpinBox *>(c->parentWidget()) || qobject_cast<QComboBox *>(c->parentWidget())) return false;   // its inner field
        return qobject_cast<QAbstractButton *>(c) || qobject_cast<QAbstractItemView *>(c) || qobject_cast<QComboBox *>(c) || qobject_cast<QLineEdit *>(c)
            || qobject_cast<QAbstractSpinBox *>(c) || qobject_cast<QPlainTextEdit *>(c);
    }
    static QString nameOf(QWidget *c)
    {
        if (!c->accessibleName().isEmpty()) return c->accessibleName();
        if (auto *b = qobject_cast<QAbstractButton *>(c)) return b->text();
        if (auto *e = qobject_cast<QLineEdit *>(c)) return e->placeholderText();
        return {};
    }
};

} // namespace updraft::test
