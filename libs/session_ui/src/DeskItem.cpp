#include "updraft/session_ui/DeskItem.h"

#include <QQuickWindow>

#include <utility>

namespace updraft::fleet_ui
{

DeskItem::DeskItem(QQuickItem* parent)
    : QQuickPaintedItem(parent)
{
    setOpaquePainting(true);
    setActiveFocusOnTab(true);
    setAcceptedMouseButtons(Qt::AllButtons);
    setAcceptHoverEvents(true);
}

void DeskItem::setPane(DeskPane* pane)
{
    if (pane == m_pane)
    {
        return;
    }

    if (m_pane)
    {
        m_pane->disconnect(this);
    }

    m_pane = pane;

    if (pane)
    {
        const auto onChanged = [this]
        {
            update();
            tellCapturing();
        };

        connect(pane, &DeskPane::changed, this, onChanged);
        connect(pane, &DeskPane::sized, this, &DeskItem::sized);

        const auto onKeyboardReleased = [this]
        {
            setFocus(false);
        };

        connect(pane, &DeskPane::keyboardReleased, this, onKeyboardReleased);
        connect(pane, &DeskPane::pointerChanged, this, &DeskItem::showPointer);
        resize();
    }

    showPointer();
    emit paneChanged();
    emit sized();
}

void DeskItem::tellCapturing()
{
    if (std::exchange(m_captured, capturing()) != capturing())
    {
        emit capturingChanged();
    }
}

void DeskItem::showPointer()
{
    if (const auto cursor = m_pane ? m_pane->cursor() : std::nullopt)
    {
        setCursor(*cursor);
    }
    else
    {
        unsetCursor();
    }
}

void DeskItem::resize()
{
    if (m_pane && width() > 0 && height() > 0)
    {
        m_pane->setSize(size(), window() ? window()->effectiveDevicePixelRatio() : 1);
    }
}

void DeskItem::geometryChange(const QRectF& now, const QRectF& before)
{
    QQuickPaintedItem::geometryChange(now, before);

    if (now.size() != before.size())
    {
        resize();
    }
}

void DeskItem::itemChange(ItemChange change, const ItemChangeData& value)
{
    QQuickPaintedItem::itemChange(change, value);

    if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange)
    {
        resize();
    }
}

void DeskItem::paint(QPainter* p)
{
    if (m_pane)
    {
        m_pane->paint(*p, hasActiveFocus(), m_ring);
    }
}

// Every key is taken before the window's own shortcuts see it.
bool DeskItem::event(QEvent* e)
{
    if (e->type() != QEvent::ShortcutOverride)
    {
        return QQuickPaintedItem::event(e);
    }

    e->setAccepted(m_pane && m_pane->control());
    return e->isAccepted();
}

void DeskItem::mousePressEvent(QMouseEvent* e)
{
    forceActiveFocus(Qt::MouseFocusReason);
    e->setAccepted(m_pane && m_pane->press(*e));
}

void DeskItem::focusInEvent(QFocusEvent* e)
{
    QQuickPaintedItem::focusInEvent(e);
    tellCapturing();
    update();
}

void DeskItem::focusOutEvent(QFocusEvent* e)
{
    if (m_pane)
    {
        m_pane->releaseAll();
    }

    QQuickPaintedItem::focusOutEvent(e);
    tellCapturing();
    update();
}

} // namespace updraft::fleet_ui
