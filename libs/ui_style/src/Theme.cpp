#include "updraft/ui_style/Theme.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QEvent>
#include <QMetaObject>
#include <QPainter>
#include <QStyle>

namespace updraft::ui_style {

bool isDark(const QPalette &p) { return p.color(QPalette::Window).lightness() < 128; }

QColor mix(const QColor &a, const QColor &b, qreal t)
{
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
                            float(a.blueF() + (b.blueF() - a.blueF()) * t), float(a.alphaF() + (b.alphaF() - a.alphaF()) * t));
}

QColor toneColor(Tone t, const QPalette &p)
{
    const bool d = isDark(p);
    switch (t) {
    case Tone::Accent: return d ? QColor(0x60, 0xa5, 0xfa) : QColor(0x1d, 0x4e, 0xd8);
    case Tone::Success: return d ? QColor(0x34, 0xd3, 0x99) : QColor(0x04, 0x78, 0x57);
    case Tone::Warning: return d ? QColor(0xfb, 0xbf, 0x24) : QColor(0xb4, 0x53, 0x09);
    case Tone::Danger: return d ? QColor(0xf8, 0x71, 0x71) : QColor(0xb9, 0x1c, 0x1c);
    case Tone::Neutral: case Tone::None: break;
    }
    return mutedText(p);
}

QColor mutedText(const QPalette &p) { return mix(p.color(QPalette::Window), p.color(QPalette::WindowText), isDark(p) ? 0.62 : 0.58); }

QColor hairline(const QPalette &p)
{
    return isDark(p) ? QColor(255, 255, 255, 28) : QColor(0, 0, 0, 30);
}

QString css(const QColor &c)
{
    return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(QString::number(c.alphaF(), 'f', 3));
}

static QColor alpha(QColor c, qreal a) { c.setAlphaF(float(a)); return c; }

// A publisher's own colour on the setup wizard's main button and progress; everything else keeps the platform's controls.
static QString accentStyle(const QColor &accent, bool dark)
{
    const QString onAccent = accent.lightnessF() > 0.68 ? QStringLiteral("#111827") : QStringLiteral("white");
    return QStringLiteral(R"(
QPushButton#primary { background: @A@; border: 1px solid @A@; border-radius: 6px; padding: 4px 14px; min-height: 18px; color: @ON@; font-weight: 600; }
QPushButton#primary:hover { background: @HOVER@; border-color: @HOVER@; }
QPushButton#primary:disabled { background: @OFF@; border-color: transparent; }
QProgressBar { background: rgba(128,128,128,0.25); border: none; border-radius: 4px; min-height: 8px; max-height: 8px; }
QProgressBar::chunk { border-radius: 4px; background: @A@; }
)").replace(QStringLiteral("@A@"), css(accent)).replace(QStringLiteral("@ON@"), onAccent)
        .replace(QStringLiteral("@HOVER@"), css(dark ? accent.lighter(115) : accent.darker(115))).replace(QStringLiteral("@OFF@"), css(alpha(accent, 0.35)));
}

QString styleSheet(const QPalette &p, const QColor &accent)
{
    const bool d = isDark(p);
    const QColor window = p.color(QPalette::Window), text = p.color(QPalette::WindowText), white(255, 255, 255);
    const QColor base = d ? mix(window, Qt::black, 0.18) : white;
    const QList<std::pair<QString, QColor>> colours{
        {QStringLiteral("@CARD@"), d ? mix(window, white, 0.035) : mix(window, white, 0.75)}, {QStringLiteral("@LINE@"), hairline(p)},
        {QStringLiteral("@MUTED@"), mutedText(p)}, {QStringLiteral("@TEXT@"), text}, {QStringLiteral("@BASE@"), base},
        {QStringLiteral("@ALT@"), d ? mix(base, white, 0.025) : QColor(0xf7, 0xf8, 0xfa)}, {QStringLiteral("@HOVER@"), alpha(text, 0.08)},
        {QStringLiteral("@SELECTED@"), alpha(p.color(QPalette::Highlight), d ? 0.38 : 0.18)}};
    QString s = QStringLiteral(R"(
QFrame#card { background: @CARD@; border: 1px solid @LINE@; border-radius: 8px; }
QFrame#card QLabel { background: transparent; }
QLabel[muted="true"] { color: @MUTED@; }
QLabel#title { font-size: 18px; font-weight: 600; }
QLabel#sectionTitle { font-size: 14px; font-weight: 600; }

QToolButton#flat { border: none; border-radius: 5px; padding: 3px 8px; color: @MUTED@; background: transparent; }
QToolButton#flat::menu-indicator { image: none; }
QToolButton#flat:hover, QToolButton#flat:checked { color: @TEXT@; background: @HOVER@; }

QTableView { background: @BASE@; alternate-background-color: @ALT@; border: 1px solid @LINE@; border-radius: 6px;
             gridline-color: transparent; selection-background-color: @SELECTED@; selection-color: @TEXT@; outline: 0; }
QTableView::item { padding: 0 8px; border: none; }
QTableView::item:selected { background: @SELECTED@; color: @TEXT@; }
QHeaderView { background: transparent; }
QHeaderView::section { background: transparent; color: @MUTED@; border: none; border-bottom: 1px solid @LINE@; padding: 6px 12px; font-weight: 600; }
QTableCornerButton::section { background: transparent; border: none; }

QPlainTextEdit#log { background: @ALT@; border: 1px solid @LINE@; border-radius: 6px; padding: 4px; color: @MUTED@; }
)");
    for (const auto &[name, colour] : colours) s.replace(name, css(colour));
    return accent.isValid() ? s + accentStyle(accent, d) : s;
}

QString calloutStyle(Tone t, const QPalette &p)
{
    const QColor c = toneColor(t, p);
    return QStringLiteral("QFrame#callout { background: %1; border: 1px solid %2; border-radius: 8px; }"
                          "QFrame#callout QLabel { background: transparent; border: none; color: %3; }")
        .arg(css(alpha(c, isDark(p) ? 0.16 : 0.10)), css(alpha(c, 0.45)), css(p.color(QPalette::WindowText)));
}

// Re-applies a call-out's style once a palette change has reached every widget (the window's palette is the
// one the sheet is built from, and it may not be updated yet when the call-out hears of the change).
class Callout::Follower : public QObject {
public:
    explicit Follower(QWidget *w) : QObject(w) { w->installEventFilter(this); }

    bool eventFilter(QObject *o, QEvent *e) override
    {
        const auto t = e->type();
        if ((t == QEvent::PaletteChange || t == QEvent::ApplicationPaletteChange) && !m_queued) {
            m_queued = true;
            QMetaObject::invokeMethod(this, [this, w = static_cast<QWidget *>(o)] { m_queued = false; Callout::restyle(w); }, Qt::QueuedConnection);
        }
        return false;
    }

private:
    bool m_queued = false;
};

void Callout::apply(QWidget *w, Tone t)
{
    if (!w) return;
    w->setProperty("calloutTone", int(t));
    if (!w->property("calloutFollowed").toBool()) {
        w->setProperty("calloutFollowed", true);
        new Follower(w);
    }
    restyle(w);
}

Tone Callout::toneOf(const QWidget *w) { return Tone(w->property("calloutTone").toInt()); }

void Callout::restyle(QWidget *w)
{
    const Tone t = toneOf(w);
    const QString sheet = t == Tone::None ? QString() : calloutStyle(t, w->window()->palette());
    if (w->styleSheet() != sheet) w->setStyleSheet(sheet);   // unchanged sheets are left alone, so this cannot loop
}

Tone toneForStatus(const QString &text)
{
    const QString t = text.trimmed().toLower();
    if (t.isEmpty()) return Tone::None;
    for (const char *w : {"fail", "error"}) if (t.contains(QLatin1String(w))) return Tone::Danger;
    for (const char *w : {"rolled back", "recall", "stopped", "paused", "warn", "cancel"}) if (t.contains(QLatin1String(w))) return Tone::Warning;
    for (const char *w : {"succeeded", "success", "up to date", "installed", "complete"}) if (t.contains(QLatin1String(w))) return Tone::Success;
    for (const char *w : {"available", "running", "working", "updating", "install", "download", "checking", "looking", "health", "%"})
        if (t.contains(QLatin1String(w))) return Tone::Accent;
    return Tone::Neutral;
}

StatusBadgeDelegate::StatusBadgeDelegate(QObject *parent, ToneFor toneFor) : QStyledItemDelegate(parent), m_toneFor(std::move(toneFor)) {}

void StatusBadgeDelegate::paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QStyleOptionViewItem opt(option);
    initStyleOption(&opt, index);
    const Tone tone = m_toneFor ? m_toneFor(index) : toneForStatus(opt.text);
    if (tone == Tone::None) { QStyledItemDelegate::paint(p, option, index); return; }
    const QString text = opt.text;
    opt.text.clear();
    const QWidget *w = opt.widget;
    QStyle *style = w ? w->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &opt, p, w);   // background and selection only

    const QColor c = toneColor(tone, opt.palette);
    QFont f = opt.font;
    f.setWeight(QFont::DemiBold);
    if (f.pointSizeF() > 0) f.setPointSizeF(f.pointSizeF() * 0.92);
    const QFontMetrics fm(f);
    const int h = fm.height() + 6, padL = 9, dot = 6, gap = 6, padR = 10;
    const QRect r = opt.rect.adjusted(10, 0, -6, 0);
    const int textW = std::min(fm.horizontalAdvance(text) + 2, r.width() - padL - dot - gap - padR);   // +2: sub-pixel rounding must not elide
    const QRectF pill(r.left(), r.center().y() - h / 2.0 + 0.5, padL + dot + gap + textW + padR, h);

    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(Qt::NoPen);
    p->setBrush(alpha(c, isDark(opt.palette) ? 0.20 : 0.12));
    p->drawRoundedRect(pill, h / 2.0, h / 2.0);
    p->setBrush(c);
    p->drawEllipse(QPointF(pill.left() + padL + dot / 2.0, pill.center().y()), dot / 2.0, dot / 2.0);
    p->setFont(f);
    p->setPen(c);
    const QRectF tr(pill.left() + padL + dot + gap, pill.top(), textW, pill.height());
    p->drawText(tr, Qt::AlignVCenter | Qt::AlignLeft, fm.elidedText(text, Qt::ElideRight, textW));
    p->restore();
}

QSize StatusBadgeDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QSize s = QStyledItemDelegate::sizeHint(option, index);
    return {s.width() + 36, std::max(s.height(), option.fontMetrics.height() + 14)};
}

} // namespace updraft::ui_style
