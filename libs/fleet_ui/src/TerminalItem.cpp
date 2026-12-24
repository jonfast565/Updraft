#include "updraft/fleet_ui/TerminalItem.h"

#include <QCursor>

#include <utility>

namespace updraft::fleet_ui {

TerminalItem::TerminalItem(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setOpaquePainting(true);
    setFlags(ItemHasContents | ItemAcceptsInputMethod);
    setActiveFocusOnTab(true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    setCursor(Qt::IBeamCursor);
    const QSizeF s = m_pane.sizeFor(100, 32);
    setImplicitSize(s.width(), s.height());
    connect(&m_pane, &TerminalPane::changed, this, [this] {
        update();
        if (std::exchange(m_moved, false)) emit scrolled();
        if (std::exchange(m_captured, capturing()) != capturing()) emit capturingChanged();
    });
    connect(&m_pane, &TerminalPane::scrolled, this, [this] { m_moved = true; });
    connect(&m_pane, &TerminalPane::keyboardReleased, this, [this] { setFocus(false); });
}

void TerminalItem::paint(QPainter *p) { m_pane.paint(*p, hasActiveFocus(), m_ring); }

void TerminalItem::geometryChange(const QRectF &now, const QRectF &before)
{
    QQuickPaintedItem::geometryChange(now, before);
    if (now.size() != before.size() && !now.isEmpty()) m_pane.setSize(now.size());
}

bool TerminalItem::event(QEvent *e)
{
    if (e->type() != QEvent::ShortcutOverride) return QQuickPaintedItem::event(e);
    e->setAccepted(m_pane.takes(*static_cast<QKeyEvent *>(e)));
    return e->isAccepted();
}

void TerminalItem::keyPressEvent(QKeyEvent *e) { e->setAccepted(m_pane.key(*e)); }

void TerminalItem::mousePressEvent(QMouseEvent *e)
{
    forceActiveFocus(Qt::MouseFocusReason);
    m_pane.press(*e);
}

void TerminalItem::hoverMoveEvent(QHoverEvent *e)
{
    m_pane.move(QMouseEvent(QEvent::MouseMove, e->position(), e->globalPosition(), Qt::NoButton, Qt::NoButton, e->modifiers()));
}

void TerminalItem::focusInEvent(QFocusEvent *e)
{
    QQuickPaintedItem::focusInEvent(e);
    emit capturingChanged();
    update();
}

void TerminalItem::focusOutEvent(QFocusEvent *e)
{
    QQuickPaintedItem::focusOutEvent(e);
    emit capturingChanged();
    update();
}

void TerminalItem::inputMethodEvent(QInputMethodEvent *e)
{
    m_pane.inputMethod(*e);
    e->accept();
}

QVariant TerminalItem::inputMethodQuery(Qt::InputMethodQuery q) const
{
    if (q == Qt::ImEnabled) return m_pane.active();
    if (q == Qt::ImCursorRectangle) return m_pane.cursorRect();
    return QQuickPaintedItem::inputMethodQuery(q);
}

} // namespace updraft::fleet_ui
