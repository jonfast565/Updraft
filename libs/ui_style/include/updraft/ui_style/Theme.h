#pragma once
#include "updraft/ui_style/Export.h"

#include <QColor>
#include <QPalette>
#include <QStyledItemDelegate>
#include <QWidget>

#include <functional>

namespace updraft::ui_style {

enum class Tone { None, Neutral, Accent, Success, Warning, Danger };

UPDRAFT_UI_STYLE_EXPORT bool isDark(const QPalette &p);
// Foreground colour for a tone, readable on the palette's Base/Window in light and dark mode.
UPDRAFT_UI_STYLE_EXPORT QColor toneColor(Tone t, const QPalette &p);
UPDRAFT_UI_STYLE_EXPORT QColor mix(const QColor &a, const QColor &b, qreal t);
UPDRAFT_UI_STYLE_EXPORT QColor mutedText(const QPalette &p);
UPDRAFT_UI_STYLE_EXPORT QColor hairline(const QPalette &p);   // borders and separators
UPDRAFT_UI_STYLE_EXPORT QString css(const QColor &c);         // rgba(r,g,b,a) for style sheets

// Style sheet shared by every window, for what the platform has no control for: cards (objectName "card"), tables, muted
// labels (property muted=true), headings and flat tool buttons. Buttons, fields, tabs and progress bars stay native: a rule
// for them here would switch the platform's drawing off. Built from the palette: re-apply it on QEvent::PaletteChange.
// `accent` is the setup wizard's publisher colour, the one case where the main button is not the platform's.
UPDRAFT_UI_STYLE_EXPORT QString styleSheet(const QPalette &p, const QColor &accent = QColor());
// A call-out (banner) in a tone: tinted background, tone-coloured border.
UPDRAFT_UI_STYLE_EXPORT QString calloutStyle(Tone t, const QPalette &p);

// Puts a call-out style on a frame or label and keeps it in step with the palette: the sheet holds colours, so one
// built in light mode would keep near-black text after a switch to dark. Use this rather than calloutStyle directly.
class UPDRAFT_UI_STYLE_EXPORT Callout {
public:
    static void apply(QWidget *w, Tone t);   // Tone::None clears the style
    static Tone toneOf(const QWidget *w);

private:
    class Follower;
    static void restyle(QWidget *w);
};

// Classifies the free-text states the agent and the window show (idle, Installing 40%, Succeeded, Failed, …).
UPDRAFT_UI_STYLE_EXPORT Tone toneForStatus(const QString &text);

// Paints a cell's text as a rounded pill with a status dot. The item's text is left as it is (views and tests read
// it); only the painting changes. Cells whose tone is Tone::None are drawn normally.
class UPDRAFT_UI_STYLE_EXPORT StatusBadgeDelegate : public QStyledItemDelegate {
public:
    using ToneFor = std::function<Tone(const QModelIndex &)>;
    explicit StatusBadgeDelegate(QObject *parent, ToneFor toneFor = {});
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
    ToneFor m_toneFor;
};

} // namespace updraft::ui_style
