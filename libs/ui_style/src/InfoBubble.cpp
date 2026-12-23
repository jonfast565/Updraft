#include "updraft/ui_style/InfoBubble.h"

#include "updraft/ui_style/Icons.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QScreen>

namespace updraft::ui_style {

InfoBubble::InfoBubble(const QString &about, const QString &text, QWidget *parent) : QToolButton(parent)
{
    setIcon(ui_style::icon(Glyph::Info));
    setIconSize(QSize(14, 14));
    setAutoRaise(true);
    // macOS draws a box around every tool button; this one shows only its icon, and a ring for the keyboard
    setStyleSheet(QStringLiteral("QToolButton { border: 1px solid transparent; border-radius: 5px; padding: 3px; background: transparent; }"
                                 "QToolButton:hover { background: rgba(128, 128, 128, 0.22); }"
                                 "QToolButton:focus { border-color: palette(highlight); }"));
    setFocusPolicy(Qt::TabFocus);
    setCursor(Qt::PointingHandCursor);
    setAccessibleName(tr("More about %1").arg(about));
    setExplanation(text);
    connect(this, &QToolButton::clicked, this, &InfoBubble::open);
}

void InfoBubble::setExplanation(const QString &text)
{
    m_text = text;
    setToolTip(QStringLiteral("<qt>%1</qt>").arg(text.toHtmlEscaped().replace(u'\n', QStringLiteral("<br>"))));   // rich text wraps
    setAccessibleDescription(text);
}

void InfoBubble::open()
{
    if (m_bubble) return;
    auto *f = new QFrame(this, Qt::Popup);   // a click elsewhere or Escape closes it
    f->setAttribute(Qt::WA_DeleteOnClose);
    f->setFrameShape(QFrame::StyledPanel);
    auto *words = new QLabel(m_text);
    words->setTextFormat(Qt::PlainText);
    words->setWordWrap(true);
    words->setFixedWidth(320);
    auto *l = new QHBoxLayout(f);
    l->setContentsMargins(14, 12, 14, 12);
    l->addWidget(words);
    m_bubble = f;
    connect(f, &QObject::destroyed, this, [this] { m_bubble = nullptr; });
    f->adjustSize();
    QPoint at = mapToGlobal(QPoint(0, height() + 4));
    if (const QScreen *s = screen()) {
        const QRect room = s->availableGeometry();
        at.setX(qBound(room.left(), at.x(), qMax(room.left(), room.right() - f->width())));
        if (at.y() + f->height() > room.bottom()) at.setY(mapToGlobal(QPoint(0, -4)).y() - f->height());
    }
    f->move(at);
    f->show();
}

QHBoxLayout *InfoBubble::beside(QWidget *w, InfoBubble *info, bool stretch)
{
    auto *l = new QHBoxLayout;
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(4);
    if (auto *label = qobject_cast<QLabel *>(w); label && !stretch) label->setWordWrap(false);   // else it wraps although there is room
    l->addWidget(w, stretch ? 1 : 0);
    l->addWidget(info, 0, Qt::AlignVCenter);
    if (!stretch) l->addStretch(1);
    return l;
}

QHBoxLayout *InfoBubble::beside(QWidget *w, const QString &about, const QString &text, bool stretch)
{
    return beside(w, new InfoBubble(about, text), stretch);
}

} // namespace updraft::ui_style
